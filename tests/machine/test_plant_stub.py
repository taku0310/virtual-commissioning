"""模擬設備の動きの単体テスト。通信はしない。"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "acceptance"))

from plant_stub import Plant  # noqa: E402

CONV, CYL, STOP = 0x01, 0x02, 0x04
PRESENT, AT_STOPPER, UP, DOWN, DOOR = 0x01, 0x02, 0x04, 0x08, 0x100


def run(plant, outputs, seconds, dt=0.02):
    for _ in range(round(seconds / dt)):
        inputs = plant.step([outputs, 0, 0, 0], dt)
    return inputs


def test_work_placed_while_conveyor_stopped():
    assert Plant().step([STOP, 0, 0, 0], 0.02) == [PRESENT | UP | DOOR, 0, 0, 0, 0]


def test_work_moves_only_with_conveyor():
    p = Plant()
    assert run(p, STOP, 5) == [PRESENT | UP | DOOR, 0, 0, 0, 0]
    assert run(p, STOP | CONV, 0.58)[0] == PRESENT | UP | DOOR
    assert run(p, STOP | CONV, 0.02)[0] == UP | DOOR
    assert run(p, STOP | CONV, 0.58)[0] == UP | DOOR
    assert run(p, STOP | CONV, 0.02)[0] == AT_STOPPER | UP | DOOR


def test_stopper_holds_work():
    p = Plant()
    run(p, STOP, 0.02)
    assert run(p, STOP | CONV, 60)[0] == AT_STOPPER | UP | DOOR
    assert p.completed == 0


def test_work_leaves_when_stopper_open():
    p = Plant()
    run(p, STOP, 0.02)
    run(p, STOP | CONV, 2)
    assert run(p, CONV, 0.58)[0] == AT_STOPPER | UP | DOOR
    assert run(p, CONV, 0.02)[0] == UP | DOOR
    assert p.completed == 1
    assert run(p, CONV, 5)[0] == UP | DOOR  # コンベアが止まるまで、次のワークは置かない
    assert run(p, STOP, 0.02)[0] == PRESENT | UP | DOOR


def test_cylinder_has_no_limit_while_moving():
    p = Plant()
    assert run(p, CYL | STOP, 0.58)[0] == PRESENT | DOOR
    assert run(p, CYL | STOP, 0.02)[0] == PRESENT | DOWN | DOOR
    assert run(p, STOP, 0.58)[0] == PRESENT | DOOR
    assert run(p, STOP, 0.02)[0] == PRESENT | UP | DOOR


def test_door():
    p = Plant()
    p.door_closed = False
    assert run(p, 0, 0.02)[0] == PRESENT | UP


def test_events():
    p = Plant()
    run(p, STOP, 0.02)
    run(p, STOP | CONV, 1.2)
    run(p, STOP | CYL, 0.6)
    assert p.events == ["S_WORK_PRESENT+", "S_WORK_PRESENT-", "S_WORK_STOPPER+", "S_CYL_UP-", "S_CYL_DOWN+"]
