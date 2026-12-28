"""受け入れ試験の準備。tests/acceptance/run.sh から動かす。"""
from __future__ import annotations

import os

import pytest

from oip_client import OipClient
from oip_sim import OipSim
from stack import IO_HOST, IO_SERVICES, OIP_SERVICE, PLC_SERVICE, Stack, wait_until

# 入力の書き込みを見張る時間。試験用のクライアントは書き続けないので、使うときは見張らない。
NO_TIMEOUT = 0
INPUT_TIMEOUT_MS = 1000

_measured: list[str] = []


def pytest_collection_modifyitems(items):
    if items and os.environ.get("VRIO_NETWORK") != "vc_test_net":
        raise pytest.UsageError("bash tests/acceptance/run.sh で動かしてください")


def pytest_terminal_summary(terminalreporter):
    if _measured:
        terminalreporter.section("測った値")
        for line in _measured:
            terminalreporter.write_line(line)


@pytest.fixture
def measure(request):
    return lambda text: _measured.append(f"{request.node.name}: {text}")


def _started(stack: Stack, *services: str):
    stack.down()
    try:
        if services:
            stack.up(*services)
        yield stack
    finally:
        stack.down()


@pytest.fixture(scope="module")
def io_only():
    """仮想リモートI/Oだけ。1つのファイルで full_stack と一緒に使わない。"""
    yield from _started(Stack(NO_TIMEOUT), *IO_SERVICES)


@pytest.fixture(scope="module")
def full_stack():
    """仮想リモートI/Oと代役PLC。"""
    yield from _started(Stack(NO_TIMEOUT), *IO_SERVICES, PLC_SERVICE)


@pytest.fixture(scope="module")
def oip_points():
    """仮想リモートI/Oと、144点を1点ずつ読み書きする画面なしのOIP。"""
    for _stack in _started(Stack(NO_TIMEOUT, "points"), *IO_SERVICES, OIP_SERVICE):
        sim = OipSim()
        wait_until(lambda: sim.ready() and sim.state()["connected"], 30, "OIPの接続", 0.2)
        yield sim


@pytest.fixture
def oip_stack():
    """仮想リモートI/O、代役PLC、小型設備のシーンを動かす画面なしのOIP。途中で止める試験があるので、毎回作り直す。"""
    yield from _started(Stack(INPUT_TIMEOUT_MS), *IO_SERVICES, PLC_SERVICE, OIP_SERVICE)


@pytest.fixture
def empty_stack():
    """oip_stack と同じ設定で、まだ何も起動していない。起動の順番を試すため。"""
    yield from _started(Stack(INPUT_TIMEOUT_MS))


@pytest.fixture
def oip():
    """OIPの代わりの、試験用のModbusクライアント。"""
    client = OipClient(IO_HOST)
    yield client
    client.close()
