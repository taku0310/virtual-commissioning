"""受け入れ試験の準備。tests/acceptance/run.sh から動かす。"""
from __future__ import annotations

import os

import pytest

from oip_client import OipClient
from stack import IO_HOST, IO_SERVICES, Stack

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


def _started(*services: str):
    stack = Stack()
    stack.down()
    try:
        stack.up(*services)
        yield stack
    finally:
        stack.down()


@pytest.fixture(scope="module")
def io_only():
    """仮想リモートI/Oだけ。1つのファイルで full_stack と一緒に使わない。"""
    yield from _started(*IO_SERVICES)


@pytest.fixture(scope="module")
def full_stack():
    """仮想リモートI/Oと代役PLC。"""
    yield from _started()


@pytest.fixture
def oip():
    client = OipClient(IO_HOST)
    yield client
    client.close()
