import os
import time
import cv2
import numpy as np
import pyautogui
import pygetwindow as gw
from typing import Dict, Tuple, Optional
# cairosvg is no longer needed for this class
# import cairosvg

def enable_corner_failsafe():
    """
    Turns on pyautogui's fail-safe for all four corners of the (primary) screen: with the mouse in one,
    the next pyautogui call raises pyautogui.FailSafeException. pyautogui only checks (0, 0) by default.
    """
    width, height = pyautogui.size()
    pyautogui.FAILSAFE = True
    pyautogui.FAILSAFE_POINTS = [(0, 0), (width - 1, 0), (0, height - 1), (width - 1, height - 1)]

def mouse_in_corner() -> bool:
    """Whether the mouse is in one of the fail-safe corners (the user's signal to stop moving it)."""
    return pyautogui.FAILSAFE and tuple(pyautogui.position()) in pyautogui.FAILSAFE_POINTS

class BoardLocator:
    """
    Finds the 4-player chessboard on screen by locating the four kings,
    determining the board's orientation, and calculating a precise vector-based
    coordinate system for the squares.
    This version uses pre-rendered PNG templates for the kings.
    """
    def __init__(self, king_png_path: str, window_title: str, confidence: float = 0.95):
        self.king_path = king_png_path
        self.window_title = window_title # Note: This is now just for reference/logging
        self.confidence = confidence
        self.king_templates = self._load_king_template_pairs()

    def _load_king_template_pairs(self) -> Dict[str, Dict[str, np.ndarray]]:
        """
        Loads the eight king PNGs (light and dark versions for each color)
        into OpenCV format with transparency.
        """
        templates = {}
        king_map = {
            'R': 'r', # Maps internal color code to filename prefix
            'B': 'b',
            'Y': 'y',
            'G': 'g',
        }
        print("Loading king templates from PNG files...")
        for color_code, prefix in king_map.items():
            light_path = os.path.join(self.king_path, f"{prefix}k_light.png")
            dark_path = os.path.join(self.king_path, f"{prefix}k_dark.png")

            # Check if files exist before trying to load
            if not os.path.exists(light_path):
                raise FileNotFoundError(f"King template not found at {light_path}.")
            if not os.path.exists(dark_path):
                raise FileNotFoundError(f"King template not found at {dark_path}.")

            # Load images with alpha channel
            light_img = cv2.imread(light_path, cv2.IMREAD_UNCHANGED)
            dark_img = cv2.imread(dark_path, cv2.IMREAD_UNCHANGED)

            if light_img is None or dark_img is None:
                raise IOError(f"Could not read image files for {color_code} King.")
            
            templates[color_code] = {'light': light_img, 'dark': dark_img}
            print(f"  - Loaded {color_code} King templates (light and dark).")
        return templates

    def _find_piece_center(self, screenshot: np.ndarray, template: np.ndarray) -> Optional[Tuple[int, int]]:
        """Finds the center of a given piece template within a screenshot."""
        max_val, max_loc = self._match(screenshot, template)

        if max_val >= self.confidence:
            h, w = template.shape[:2]
            return (max_loc[0] + w // 2, max_loc[1] + h // 2)
        return None

    def _match(self, screenshot: np.ndarray, template: np.ndarray) -> Tuple[float, Tuple[int, int]]:
        """The best score of a piece template within a screenshot, and the top-left corner where it scores it."""
        # Ensure template has an alpha channel for masking
        if template.shape[2] < 4:
            print(f"Warning: Template is missing alpha channel. Results may be inaccurate.")
            # Fallback to simple template matching if no alpha
            screenshot_gray = cv2.cvtColor(screenshot, cv2.COLOR_BGR2GRAY)
            template_gray = cv2.cvtColor(template, cv2.COLOR_BGR2GRAY)
            res = cv2.matchTemplate(screenshot_gray, template_gray, cv2.TM_CCOEFF_NORMED)
        else:
            # Use alpha mask for more precise matching
            screenshot_bgr = cv2.cvtColor(screenshot, cv2.COLOR_BGRA2BGR)
            template_bgr = template[:, :, :3]
            alpha_mask = template[:, :, 3]
            res = cv2.matchTemplate(screenshot_bgr, template_bgr, cv2.TM_CCORR_NORMED, mask=alpha_mask)

        _, max_val, _, max_loc = cv2.minMaxLoc(res)
        return max_val, max_loc

    def calibrate(self, setup: str = 'modern', king_squares: Optional[Dict[str, Tuple[int, int]]] = None) -> Optional[Dict]:
        """
        Main public method. Finds kings on the full screen using a two-step
        (light/dark) search, calculates geometry, and performs a sanity check.
        king_squares gives the (col, row) each king stands on, e.g. {'R': (7, 0), ...}, for a board
        that isn't at the start; without it the kings must be on their start squares for `setup`.
        NOTE: Assumes the correct window has ALREADY been brought to the foreground by the caller.
        """
        print("Taking a screenshot of the entire screen...")
        try:
            screenshot = pyautogui.screenshot()
            screenshot_cv = cv2.cvtColor(np.array(screenshot), cv2.COLOR_RGB2BGRA)
        except Exception as e:
            print(f"Error capturing full-screen screenshot: {e}")
            return None

        print("Searching for kings on screen...")
        king_coords_raw = {}
        for color, template_pair in self.king_templates.items():
            coords = None
            
            # 1. Try to find the light version first
            print(f"  - Searching for {color} King (light version)...")
            coords = self._find_piece_center(screenshot_cv, template_pair['light'])

            # 2. If not found, try the dark version
            if coords is None:
                print(f"    - Light version not found. Trying dark version...")
                coords = self._find_piece_center(screenshot_cv, template_pair['dark'])
            
            # 3. Check the final result and store it or fail
            if coords:
                king_coords_raw[color] = np.array(coords, dtype=float)
                print(f"  - Found {color} King at {coords}")
            else:
                print(f"  - FAILED to find {color} King (both light and dark versions). Calibration aborted.")
                print(f"    Suggestion: Ensure the game window is fully visible and not obscured.")
                return None
        
        if len(king_coords_raw) != 4:
            # This check is somewhat redundant now but good for safety
            print("ERROR: Could not locate all four kings. Is it the start of the game?")
            return None
        
        print(f"\nAll kings found. Calculating board geometry for '{setup}' setup using vector math...")
        return self._calculate_geometry(king_coords_raw, setup, king_squares)

    def verify(self, board_config: Dict, king_squares: Dict[str, Tuple[int, int]]) -> bool:
        """
        Whether the board on screen still fits board_config. A calibration taken while the window still showed
        an earlier game, with the kings on the same squares but the board turned to another seat, fits that
        board exactly and passes every check in calibrate; once the new game is shown, its arrows are turned
        by 90 or 180 degrees. king_squares gives the (col, row) of each king in the current position: each is
        looked for around the pixel the grid gives its square, and the color whose template scores best there
        decides (the threshold alone can't tell the colors apart: the red template scores 0.986 on a yellow
        king). The grid fits when more kings are found of their own color than of another; a king that isn't
        found (under an arrow, or not yet redrawn after its move) counts for neither, and so does a grey one
        (its player is out), told apart by its saturation since it scores high on every template. A turned
        board shows other colors' kings on the squares, a moved one none.
        NOTE: Assumes the correct window has ALREADY been brought to the foreground by the caller.
        """
        try:
            screenshot = pyautogui.screenshot()
            screenshot_cv = cv2.cvtColor(np.array(screenshot), cv2.COLOR_RGB2BGRA)
        except Exception as e:
            print(f"Error capturing full-screen screenshot: {e}")
            return True  # Can't tell: keep the grid

        h, w = next(iter(self.king_templates.values()))['light'].shape[:2]
        margin = int(board_config['square_size'] / 4)
        passed = wrong = 0
        for color, (col, row) in king_squares.items():
            x, y = (board_config['origin_a1_center_px'] + col * board_config['unit_vec_col'] +
                    row * board_config['unit_vec_row']).astype(int)
            top, left = max(0, y - h // 2 - margin), max(0, x - w // 2 - margin)
            crop = screenshot_cv[top:y + h // 2 + margin + 1, left:x + w // 2 + margin + 1]
            if crop.shape[0] < h or crop.shape[1] < w:
                continue
            score, best, template, (bx, by) = self._best_king(crop)
            if score < self.confidence:
                continue
            # A grey king (its player is out) scores high on every color's template: only a colored one counts
            mask = template[:, :, 3] > 0
            patch = crop[by:by + h, bx:bx + w, :3]
            if self._saturation(patch, mask) < self._saturation(template[:, :, :3], mask) / 2:
                continue
            if best == color:
                passed += 1
            else:
                wrong += 1
        return passed > wrong

    def _best_king(self, image: np.ndarray):
        """(score, color, template, top-left corner) of the king template that scores best in the image."""
        best = None
        for color, pair in self.king_templates.items():
            for template in pair.values():
                score, loc = self._match(image, template)
                if best is None or score > best[0]:
                    best = (score, color, template, loc)
        return best

    @staticmethod
    def _saturation(image_bgr: np.ndarray, mask: np.ndarray) -> float:
        """Mean HSV saturation (0-255) of the pixels under the mask."""
        return float(cv2.cvtColor(np.ascontiguousarray(image_bgr), cv2.COLOR_BGR2HSV)[:, :, 1][mask].mean())

    def _calculate_geometry(self, king_coords: Dict[str, np.ndarray], setup: str,
                            king_squares: Optional[Dict[str, Tuple[int, int]]] = None) -> Optional[Dict]:
        """
        Uses vector math based on king positions to derive a universal board coordinate system:
        pixel = a1 center + col * unit_vec_col + row * unit_vec_row, solved by least squares over the
        four kings. The kings' algebraic positions are king_squares, or their start squares for the setup.
        """
        # Algebraic king positions (col, row)
        if king_squares:
            king_alg = king_squares
        elif setup == 'classic':
            # R=h1, Y=g14, B=a8, G=n7
            king_alg = {'R': (7, 0), 'Y': (6, 13), 'B': (0, 7), 'G': (13, 6)}
        else: # Default to 'modern'
            # R=h1, Y=g14, B=a7, G=n8
            king_alg = {'R': (7, 0), 'Y': (6, 13), 'B': (0, 6), 'G': (13, 7)}
        print(f"King squares: {king_alg}")

        colors = ['R', 'B', 'Y', 'G']
        A = np.array([[1.0, *king_alg[c]] for c in colors])
        P = np.array([king_coords[c] for c in colors], dtype=float)
        if np.linalg.matrix_rank(A) < 3:
            print("!!! CRITICAL ERROR: The king squares are in a line. Cannot calculate vectors.")
            return None

        # Rows of the solution: center of a1, unit vector for 1 column, unit vector for 1 row
        (origin_a1_center_px, unit_vec_col, unit_vec_row), *_ = np.linalg.lstsq(A, P, rcond=None)

        square_size = (np.linalg.norm(unit_vec_col) + np.linalg.norm(unit_vec_row)) / 2.0
        print(f"Calculated average square size: {square_size:.2f} pixels")

        print(f"Unit vector for 1 column (e.g., a->b): {unit_vec_col.round(2)}")
        print(f"Unit vector for 1 row (e.g., 1->2):   {unit_vec_row.round(2)}")
        print(f"Calculated origin (center of a1): {origin_a1_center_px.round(1)}")

        print("\nPerforming sanity check by re-calculating king positions...")
        errors = {}
        for color in colors:
            col_offset, row_offset = king_alg[color]
            calculated_pos = origin_a1_center_px + col_offset * unit_vec_col + row_offset * unit_vec_row
            found_pos = king_coords[color]
            error_dist = np.linalg.norm(calculated_pos - found_pos)
            errors[color] = error_dist
            print(f"  - {color} King: Found at {found_pos.astype(int)}, Calculated at {calculated_pos.astype(int)}. Error: {error_dist:.2f} pixels.")

        max_error = max(errors.values())
        if max_error > square_size / 3:
            print(f"!!! CRITICAL VALIDATION FAILED: Max error ({max_error:.1f}px) is too large. Calibration is unreliable.")
            return None

        # The board is only ever turned in steps of 90 degrees, with square cells. Without this check a wrong
        # set of king squares can still fit exactly, as a rotated grid (e.g. all four kings castled vs. their
        # start squares).
        norms = [np.linalg.norm(unit_vec_col), np.linalg.norm(unit_vec_row)]
        axis_aligned = all(min(abs(v[0]), abs(v[1])) < 0.1 * n for v, n in zip((unit_vec_col, unit_vec_row), norms))
        if square_size < 5 or not axis_aligned or abs(norms[0] - norms[1]) > 0.1 * square_size:
            print("!!! CRITICAL VALIDATION FAILED: The grid isn't axis-aligned with square cells, so the kings "
                  "don't stand on the squares assumed. Calibration is unreliable.")
            return None

        print("Sanity check passed. Calibration is valid.")
        
        return {
            'origin_a1_center_px': origin_a1_center_px,
            'unit_vec_col': unit_vec_col,
            'unit_vec_row': unit_vec_row,
            'square_size': square_size
        }