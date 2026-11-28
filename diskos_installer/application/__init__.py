# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 diskOS contributors
"""Application-level workflow contracts shared by frontends."""

from .simulation import SCENARIOS, run_simulation

__all__ = ["SCENARIOS", "run_simulation"]
