from __future__ import annotations

import math
from dataclasses import dataclass

import torch
from torch import nn
from torch.nn import functional as F

from .architecture import (
    ACCUMULATOR_DIMENSIONS,
    ACTIVATION_SCALE,
    DENSE_BIAS_SCALE,
    DENSE_WEIGHT_SCALE,
    INPUT_DIMENSIONS,
    L1_DIMENSIONS,
    L1_TRUNK_DIMENSIONS,
    L2_DIMENSIONS,
    L2_INPUT_DIMENSIONS,
    LAYER_STACK_COUNT,
    NNUE_TO_VALUE_SCALE,
    OUTPUT_SCALE,
    POOLED_DIMENSIONS,
    POSITIONAL_VALUE_SCALE,
    PSQT_BUCKET_COUNT,
    PSQT_WEIGHT_SCALE,
    TRANSFORMED_DIMENSIONS,
)


def _ste_round(x: torch.Tensor) -> torch.Tensor:
    rounded = torch.round(x)
    return x + (rounded - x).detach()


def _ste_floor(x: torch.Tensor) -> torch.Tensor:
    floored = torch.floor(x)
    return x + (floored - x).detach()


def _ste_trunc(x: torch.Tensor) -> torch.Tensor:
    truncated = torch.trunc(x)
    return x + (truncated - x).detach()


def _fake_quant(x: torch.Tensor, scale: float, qmin: int, qmax: int) -> torch.Tensor:
    q = torch.clamp(torch.round(x * scale), qmin, qmax) / scale
    return x + (q - x).detach()


@dataclass(slots=True)
class ForwardDetails:
    value: torch.Tensor
    positional: torch.Tensor
    bypass: torch.Tensor
    psqt: torch.Tensor
    saturation_rate: torch.Tensor


class FourPCNNUE(nn.Module):
    def __init__(self) -> None:
        super().__init__()
        self.feature_bias = nn.Parameter(torch.empty(ACCUMULATOR_DIMENSIONS))
        self.feature_weight = nn.Parameter(torch.empty(INPUT_DIMENSIONS, ACCUMULATOR_DIMENSIONS))
        self.psqt_weight = nn.Parameter(torch.empty(INPUT_DIMENSIONS, PSQT_BUCKET_COUNT))

        self.l1_weight = nn.Parameter(torch.empty(LAYER_STACK_COUNT, L1_DIMENSIONS, TRANSFORMED_DIMENSIONS))
        self.l1_bias = nn.Parameter(torch.empty(LAYER_STACK_COUNT, L1_DIMENSIONS))
        self.l2_weight = nn.Parameter(torch.empty(LAYER_STACK_COUNT, L2_DIMENSIONS, L2_INPUT_DIMENSIONS))
        self.l2_bias = nn.Parameter(torch.empty(LAYER_STACK_COUNT, L2_DIMENSIONS))
        self.output_weight = nn.Parameter(torch.empty(LAYER_STACK_COUNT, L2_DIMENSIONS))
        self.output_bias = nn.Parameter(torch.empty(LAYER_STACK_COUNT))
        self.reset_parameters()

    def reset_parameters(self) -> None:
        with torch.no_grad():
            # Keep the feature transformer centered in its clipped-linear range.
            self.feature_bias.fill_(0.35)
            nn.init.normal_(self.feature_weight, mean=0.0, std=0.025)
            self.psqt_weight.zero_()

            for stack in range(LAYER_STACK_COUNT):
                nn.init.xavier_uniform_(self.l1_weight[stack], gain=0.45)
                self.l1_bias[stack].zero_()
                nn.init.xavier_uniform_(self.l2_weight[stack], gain=0.35)
                self.l2_bias[stack].zero_()
                nn.init.normal_(self.output_weight[stack], mean=0.0, std=0.025)
                self.output_bias[stack].zero_()
            # The 16th L1 neuron is the direct value bypass. Start it at zero.
            self.l1_weight[:, L1_TRUNK_DIMENSIONS, :].mul_(0.1)

    @staticmethod
    def _select_stacks(parameter: torch.Tensor, bucket: torch.Tensor) -> torch.Tensor:
        return parameter.index_select(0, bucket)

    def _parameters_for_mode(self, qat: bool):
        if not qat:
            return (
                self.feature_bias,
                self.feature_weight,
                self.psqt_weight,
                self.l1_weight,
                self.l1_bias,
                self.l2_weight,
                self.l2_bias,
                self.output_weight,
                self.output_bias,
            )
        return (
            _fake_quant(self.feature_bias, 127.0, -32768, 32767),
            _fake_quant(self.feature_weight, 127.0, -32768, 32767),
            _fake_quant(self.psqt_weight, float(PSQT_WEIGHT_SCALE), -(2**31), 2**31 - 1),
            _fake_quant(self.l1_weight, float(DENSE_WEIGHT_SCALE), -128, 127),
            _fake_quant(self.l1_bias, float(DENSE_BIAS_SCALE), -(2**31), 2**31 - 1),
            _fake_quant(self.l2_weight, float(DENSE_WEIGHT_SCALE), -128, 127),
            _fake_quant(self.l2_bias, float(DENSE_BIAS_SCALE), -(2**31), 2**31 - 1),
            _fake_quant(self.output_weight, float(DENSE_WEIGHT_SCALE), -128, 127),
            _fake_quant(self.output_bias, float(DENSE_BIAS_SCALE), -(2**31), 2**31 - 1),
        )

    def forward(
        self,
        features: torch.Tensor,
        offsets: torch.Tensor,
        side: torch.Tensor,
        bucket: torch.Tensor,
        *,
        qat: bool = False,
        return_details: bool = False,
    ) -> torch.Tensor | ForwardDetails:
        (
            feature_bias,
            feature_weight,
            psqt_weight,
            l1_weight_all,
            l1_bias_all,
            l2_weight_all,
            l2_bias_all,
            output_weight_all,
            output_bias_all,
        ) = self._parameters_for_mode(qat)

        batch = side.numel()
        accumulation = F.embedding_bag(
            features,
            feature_weight,
            offsets,
            mode="sum",
            include_last_offset=False,
        )
        accumulation = (accumulation + feature_bias).view(batch, 4, ACCUMULATOR_DIMENSIONS)

        psqt_lanes = F.embedding_bag(
            features,
            psqt_weight,
            offsets,
            mode="sum",
            include_last_offset=False,
        ).view(batch, 4, PSQT_BUCKET_COUNT)

        order_delta = side.new_tensor([0, 2, 1, 3])
        order = (side[:, None] + order_delta[None, :]) & 3
        accumulation = torch.gather(
            accumulation,
            1,
            order[:, :, None].expand(-1, -1, ACCUMULATOR_DIMENSIONS),
        )
        psqt_lanes = torch.gather(
            psqt_lanes,
            1,
            order[:, :, None].expand(-1, -1, PSQT_BUCKET_COUNT),
        )

        if qat:
            acc_i = torch.clamp(_ste_round(accumulation * ACTIVATION_SCALE), 0.0, float(ACTIVATION_SCALE))
            first_i = acc_i[:, :, :POOLED_DIMENSIONS]
            second_i = acc_i[:, :, POOLED_DIMENSIONS:]
            product_i = torch.clamp(_ste_floor((first_i * second_i) / 128.0), 0.0, float(ACTIVATION_SCALE))
            transformed = (product_i / ACTIVATION_SCALE).reshape(batch, TRANSFORMED_DIMENSIONS)
        else:
            clipped = torch.clamp(accumulation, 0.0, 1.0)
            transformed = (clipped[:, :, :POOLED_DIMENSIONS] * clipped[:, :, POOLED_DIMENSIONS:]).reshape(
                batch, TRANSFORMED_DIMENSIONS
            )

        l1_weight = self._select_stacks(l1_weight_all, bucket)
        l1_bias = self._select_stacks(l1_bias_all, bucket)
        l1 = torch.bmm(l1_weight, transformed.unsqueeze(-1)).squeeze(-1) + l1_bias

        trunk = l1[:, :L1_TRUNK_DIMENSIONS]
        bypass_unit = l1[:, L1_TRUNK_DIMENSIONS]
        if qat:
            l1_raw = trunk * DENSE_BIAS_SCALE
            squared_i = torch.clamp(_ste_floor((l1_raw * l1_raw) / float(1 << 19)), 0.0, 127.0)
            linear_i = torch.clamp(_ste_floor(l1_raw / DENSE_WEIGHT_SCALE), 0.0, 127.0)
            l2_input = torch.cat((squared_i / 127.0, linear_i / 127.0), dim=1)
        else:
            l2_input = torch.cat((torch.clamp(trunk * trunk, 0.0, 1.0), torch.clamp(trunk, 0.0, 1.0)), dim=1)

        l2_weight = self._select_stacks(l2_weight_all, bucket)
        l2_bias = self._select_stacks(l2_bias_all, bucket)
        l2 = torch.bmm(l2_weight, l2_input.unsqueeze(-1)).squeeze(-1) + l2_bias
        if qat:
            l2_i = torch.clamp(_ste_floor((l2 * DENSE_BIAS_SCALE) / DENSE_WEIGHT_SCALE), 0.0, 127.0)
            l2_activation = l2_i / 127.0
        else:
            l2_activation = torch.clamp(l2, 0.0, 1.0)

        output_weight = self._select_stacks(output_weight_all, bucket)
        output_bias = self._select_stacks(output_bias_all, bucket)
        output_unit = (output_weight * l2_activation).sum(dim=1) + output_bias

        psqt_bucket = psqt_lanes.gather(2, bucket[:, None, None].expand(-1, 4, 1)).squeeze(2)
        psqt_value = (psqt_bucket[:, 0] + psqt_bucket[:, 1] - psqt_bucket[:, 2] - psqt_bucket[:, 3]) / 4.0

        if qat:
            # Emulate the integer combination in nnue_network.cpp while preserving
            # straight-through gradients through the truncations.
            output_raw = _ste_round(output_unit * DENSE_BIAS_SCALE)
            bypass_raw = _ste_trunc(bypass_unit * (NNUE_TO_VALUE_SCALE * OUTPUT_SCALE))
            positional_value = _ste_trunc((output_raw + bypass_raw) / OUTPUT_SCALE)
            psqt_q = _ste_round(psqt_value * (4 * PSQT_WEIGHT_SCALE))
            psqt_value_engine = _ste_trunc(psqt_q / (4 * PSQT_WEIGHT_SCALE))
            value = positional_value + psqt_value_engine
        else:
            positional_main = output_unit * POSITIONAL_VALUE_SCALE
            bypass_value = bypass_unit * NNUE_TO_VALUE_SCALE
            positional_value = positional_main + bypass_value
            psqt_value_engine = psqt_value
            value = positional_value + psqt_value_engine

        if not return_details:
            return value

        dense_sat = (
            (l1_weight_all <= (-128.0 / DENSE_WEIGHT_SCALE + 1e-8))
            | (l1_weight_all >= (127.0 / DENSE_WEIGHT_SCALE - 1e-8))
        ).float().mean()
        dense_sat = dense_sat + (
            (l2_weight_all <= (-128.0 / DENSE_WEIGHT_SCALE + 1e-8))
            | (l2_weight_all >= (127.0 / DENSE_WEIGHT_SCALE - 1e-8))
        ).float().mean()
        dense_sat = dense_sat + (
            (output_weight_all <= (-128.0 / DENSE_WEIGHT_SCALE + 1e-8))
            | (output_weight_all >= (127.0 / DENSE_WEIGHT_SCALE - 1e-8))
        ).float().mean()
        dense_sat = dense_sat / 3.0
        return ForwardDetails(
            value=value,
            positional=positional_value,
            bypass=bypass_unit * NNUE_TO_VALUE_SCALE,
            psqt=psqt_value_engine,
            saturation_rate=dense_sat,
        )

    @torch.no_grad()
    def clamp_exportable_parameters_(self) -> None:
        # Dense weights are int8 in the on-disk format. Keeping them inside the
        # quantizer range during training prevents hidden export saturation.
        low = -128.0 / DENSE_WEIGHT_SCALE
        high = 127.0 / DENSE_WEIGHT_SCALE
        self.l1_weight.clamp_(low, high)
        self.l2_weight.clamp_(low, high)
        self.output_weight.clamp_(low, high)
        # Existing strong nets stay comfortably in this range. This generous
        # guard also keeps int16 accumulator overflow risk under control.
        self.feature_weight.clamp_(-8.0, 8.0)
        self.feature_bias.clamp_(-8.0, 8.0)
