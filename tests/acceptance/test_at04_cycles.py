"""AT-04: 小型設備のシーンを、代役PLCの指令で20サイクル続けて動かす。"""
from oip_sim import OipSim
from stack import wait_until

CYCLES = 20
# 番地は、I/Oリストから作った割付表の oip_address
S_WORK_PRESENT, S_WORK_STOPPER, S_CYL_UP, S_CYL_DOWN = "%IX0.0", "%IX0.1", "%IX0.2", "%IX0.3"
ONE_CYCLE = [(S_WORK_PRESENT, True), (S_WORK_PRESENT, False), (S_WORK_STOPPER, True), (S_CYL_UP, False),
             (S_CYL_DOWN, True), (S_CYL_DOWN, False), (S_CYL_UP, True), (S_WORK_STOPPER, False)]


def test_at04_20_cycles(oip_stack, measure):
    sim = OipSim()
    wait_until(sim.ready, 30, "OIPの起動", 0.2)
    t = wait_until(lambda: sim.state()["removed"] >= CYCLES, 240, f"{CYCLES}サイクル", 0.2)

    events = [(e["name"], e["value"]) for e in sim.events()]
    removed = [i for i, (name, _on) in enumerate(events) if name == "removed"]
    events = events[:removed[CYCLES - 1] + 1]
    assert [name for name, _on in events].count("spawned") == CYCLES

    signals = [e for e in events if e[0].startswith("%")]
    before_first = signals.index((S_WORK_PRESENT, True))  # シーンを開いたときの、上限とドア閉
    assert signals[before_first:] == ONE_CYCLE * CYCLES
    measure(f"{CYCLES}サイクルを {t:.1f} 秒で完了。計算の遅れは最大 {sim.state()['max_lag_ms']:.0f} ms")
