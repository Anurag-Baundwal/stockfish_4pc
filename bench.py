#!/usr/bin/env python3
import subprocess
import re
import statistics
import math
import sys
import platform
import os
import psutil
import concurrent.futures

# --- BENCHMARK CONFIGURATION ---
PERFT_DEPTH_1 = 6
PERFT_DEPTH_2 = 5

FEN_2 = "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-1-{'enPassant':('','c5:d5','','')}-x,x,x,yR,7,x,x,x/x,x,x,yP,1,yP,1,yQ,yP,yP,yP,x,x,x/x,x,x,1,yP,yN,1,yP,3,x,x,x/bR,bP,4,yP,5,gP,gR/1,yB,2,yB,1,rP,rP,3,gP,2/1,bP,bN,3,yR,3,yN,gN,gP,1/1,bB,5,bQ,1,bP,2,gP,gK/bK,bP,10,gP,1/bB,1,bP,5,yK,3,gP,gB/bN,1,gQ,bP,7,gP,1,gN/bR,bP,1,rP,gB,4,rP,2,gP,gR/x,x,x,rN,1,rP,1,rB,rN,2,x,x,x/x,x,x,1,rP,3,rP,rB,rP,x,x,x/x,x,x,rR,2,rQ,rK,2,rR,x,x,x"

CMD_POS_1 = [
    "position startpos",
    f"go perft {PERFT_DEPTH_1}",
    "quit"
]

CMD_POS_2 = [
    f"position fen {FEN_2}",
    f"go perft {PERFT_DEPTH_2}",
    "quit"
]
# -------------------------------

def erf_inv(x):
    """Inverse of math.erf()"""
    a = 8 * (math.pi - 3) / (3 * math.pi*(4 - math.pi))
    y = math.log(1 - x * x)
    z = 2 / (math.pi * a) + y / 2
    return math.copysign(math.sqrt(math.sqrt(z * z - y / a) - z), x)

def CDF(q):
    """CDF of the standard Gaussian law"""
    return 0.5 * (1 + math.erf(q / math.sqrt(2)))

def Quantile(p):
    """Quantile function of the standard Gaussian law"""
    assert(0 <= p and p <= 1)
    return math.sqrt(2)*erf_inv(2*p-1)

def rightstr(s, l):
    if len(s) > l:
        return "..."+s[3-l:]
    else:
        return s

def run_single_perft(exe_path, commands_list, cpuset):
    """Spawns an engine process for a single perft command and returns (nodes, time)."""
    exe_abs = os.path.abspath(exe_path)
    
    # stderr=subprocess.STDOUT merges errors/asserts into the output text
    proc = subprocess.Popen(
        [exe_abs], 
        stdin=subprocess.PIPE, 
        stdout=subprocess.PIPE, 
        stderr=subprocess.STDOUT, 
        text=True
    )
    
    # Set CPU affinity to isolate execution
    try:
        p = psutil.Process(proc.pid)
        if hasattr(p, 'cpu_affinity'):
            p.cpu_affinity(cpuset)
    except Exception:
        pass # Silently ignore affinity errors if OS doesn't support it
        
    # Join commands with actual newlines
    input_str = "\n".join(commands_list) + "\n"
    out, _ = proc.communicate(input=input_str)
    
    # Parse the output specifically based on Stockfish 4PC's format
    nodes_match = re.search(r"Nodes searched:\s*(\d+)", out)
    time_match = re.search(r"Time taken:\s*([0-9\.]+)s?", out)
    
    if not nodes_match or not time_match:
        print(f"\n[Error] Could not parse output from {exe_path}.")
        print(f"\n--- RAW ENGINE OUTPUT / CRASH LOG ---")
        print(out.strip() if out else "<No Output. Did the executable crash instantly?>")
        print(f"-------------------------------------\n")
        sys.exit(1)
        
    return int(nodes_match.group(1)), float(time_match.group(1))

def run_benchmark_task(exe_path, cpuset):
    """Runs both positions via separate process executions and aggregates the NPS."""
    try:
        # Run pos 1 (Startpos)
        n1, t1 = run_single_perft(exe_path, CMD_POS_1, cpuset)
        
        # Run pos 2 (Custom FEN)
        n2, t2 = run_single_perft(exe_path, CMD_POS_2, cpuset)
        
        total_nodes = n1 + n2
        total_time = max(t1 + t2, 0.000001) # Prevent division by zero
        
        return int(total_nodes / total_time)
    except Exception as e:
        print(f"\n[Error] Execution failed for {exe_path}: {e}")
        sys.exit(1)

if __name__ == "__main__":
    if len(sys.argv) != 4 or int(sys.argv[3]) < 2:
        sys.exit(f"Usage:\npython {sys.argv[0]} <base_exe> <test_exe> <#runs>\nwhere #runs >= 2")

    base_exe = sys.argv[1]
    test_exe = sys.argv[2]
    runs = int(sys.argv[3])
    base, test, diff = [], [], []

    if not os.path.exists(base_exe):
        sys.exit(f"Error: Base executable '{base_exe}' not found.")
    if not os.path.exists(test_exe):
        sys.exit(f"Error: Test executable '{test_exe}' not found.")

    # Determine CPU sets to run on (separates base and test processes to distinct physical cores)
    num_cores = psutil.cpu_count(logical=False)
    num_cpus = psutil.cpu_count()
    cpu_step = max(1, int(num_cpus / num_cores))
    cpuset = [[], []]
    
    for i in range(0, cpu_step):
        cpuset[0].extend(list(range(i, num_cpus, cpu_step*2)))
        cpuset[1].extend(list(range(i+cpu_step, num_cpus, cpu_step*2)))

    print(f"Benchmarking Stockfish 4PC...")
    print(f"  - Pos 1: startpos (Depth {PERFT_DEPTH_1})")
    print(f"  - Pos 2: custom fen (Depth {PERFT_DEPTH_2})")
    print(f"  - Executables are restarted for each position.")
    print(f"{'>':>3} {'base':>12} {'test':>12} {'diff':>10}")

    for i in range(runs):
        # Run both engines concurrently using thread pool to manage IO efficiently
        with concurrent.futures.ThreadPoolExecutor(max_workers=2) as executor:
            future_base = executor.submit(run_benchmark_task, base_exe, cpuset[i % 2])
            future_test = executor.submit(run_benchmark_task, test_exe, cpuset[(i + 1) % 2])
            
            base_nps = future_base.result()
            test_nps = future_test.result()

        base.append(base_nps)
        test.append(test_nps)
        diff.append(test_nps - base_nps)
        
        print(f"{i + 1:>3} {base_nps:>12n} {test_nps:>12n} {diff[i]:>+10n}")

    # --- STATISTICAL CALCULATIONS ---
    base_mean = statistics.mean(base)
    test_mean = statistics.mean(test)
    diff_mean = statistics.mean(diff)

    base_sdev = statistics.stdev(base, base_mean) / math.sqrt(runs)
    test_sdev = statistics.stdev(test, test_mean) / math.sqrt(runs)
    diff_sdev = statistics.stdev(diff, diff_mean) / math.sqrt(runs)

    print("\nResult of {:3n} runs\n==================".format(runs))
    print("base ({:<15s}) = {:>10n}  +/- {:n}".format(rightstr(base_exe, 15), round(base_mean), round(Quantile(0.975) * base_sdev)))
    print("test ({:<15s}) = {:>10n}  +/- {:n}".format(rightstr(test_exe, 15), round(test_mean), round(Quantile(0.975) * test_sdev)))
    print("{:22s} = {:>+10n}  +/- {:n}".format("diff", round(diff_mean), round(Quantile(0.975) * diff_sdev)))
    
    speedup = diff_mean / base_mean if base_mean != 0 else 0
    print("\nspeedup        = {:>+6.4f}".format(speedup))
    print("P(speedup > 0) = {:>7.4f}".format(CDF(diff_mean / diff_sdev) if diff_sdev != 0 else 1.0))

    # --- CPU INFO ---
    cpu = ""
    if platform.system() == "Linux" and os.path.exists("/proc/cpuinfo"):
        exp = re.compile(r"^model name\s+:\s+(.*)$")
        with open('/proc/cpuinfo', 'r') as infile:
            for line in infile:
                m = exp.match(line)
                if m:
                    cpu = m.group(1)
                    break
    if not cpu:
        cpu = platform.processor()
    if not cpu:
        cpu = "unknown"
        
    print("\nCPU:", num_cores, "x", cpu)
    print("Hyperthreading:", "off" if num_cpus == num_cores else "on", "\n")