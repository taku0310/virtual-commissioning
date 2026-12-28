"""受け入れ試験の準備。tests/acceptance/run.sh から動かす。"""
from __future__ import annotations

import os

import pytest

from oip_client import OipClient
from stack import IO_HOST, IO_SERVICES, Stack

_measured: list[str] = []
_logs: list[str] = []


def pytest_collection_modifyitems(items):
    if items and os.environ.get("VRIO_NETWORK") != "vc_test_net":
        raise pytest.UsageError("bash tests/acceptance/run.sh で動かしてください")


def pytest_terminal_summary(terminalreporter):
    if _measured:
        terminalreporter.section("測った値")
        for line in _measured:
            terminalreporter.write_line(line)
    for text in _logs:
        terminalreporter.section("失敗したときのコンテナのログ")
        terminalreporter.write_line(text)


@pytest.fixture
def measure(request):
    return lambda text: _measured.append(f"{request.node.name}: {text}")


def _started(session: pytest.Session, *services: str):
    stack = Stack()
    stack.down()
    failed_before = session.testsfailed
    ready = False
    try:
        stack.up(*services)
        ready = True
        yield stack
    finally:
        if not ready or session.testsfailed > failed_before:
            _logs.append(stack.logs())  # down() でコンテナが消える前に取る
        stack.down()


@pytest.fixture(scope="module")
def io_only(request):
    """仮想リモートI/Oだけ。1つのファイルで full_stack と一緒に使わない。"""
    yield from _started(request.session, *IO_SERVICES)


@pytest.fixture(scope="module")
def full_stack(request):
    """仮想リモートI/Oと代役PLC。"""
    yield from _started(request.session)


@pytest.fixture
def oip():
    client = OipClient(IO_HOST)
    yield client
    client.close()
