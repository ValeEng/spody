# Copyright 2026 ValeEng
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
"""Reader for the SPDYOUT_ trajectory binary.

One record = 7 doubles in this order:
    t  [s past simulation start]
    x, y, z   [km]
    vx, vy, vz [km/s]

All values are in the central-body inertial frame the propagation ran
in (ICRF-aligned for v0).
"""
from __future__ import annotations

from pathlib import Path

import numpy as np

from .headers import SPODY_BIN_MAGIC, _resolve_path, read_header

TRAJ_DTYPE = np.dtype([
    ("t",  "<f8"),
    ("x",  "<f8"),
    ("y",  "<f8"),
    ("z",  "<f8"),
    ("vx", "<f8"),
    ("vy", "<f8"),
    ("vz", "<f8"),
])
assert TRAJ_DTYPE.itemsize == 56, "trajectory record size drift"


def _read_preamble(fp, path: Path) -> float | None:
    """Check the 24-byte preamble and return the epoch of t = 0 (ET,
    seconds past J2000 TDB), leaving `fp` at the first record. Mirror
    of spody-core `spody_read_trajectory_header`: version 2 stores the
    epoch as a double in bytes 16..23 (NaN = none), version 1 has zero
    padding there and no epoch. None stands for "no epoch"."""
    version, state_dim = read_header(fp, SPODY_BIN_MAGIC)
    if version not in (1, 2):
        raise ValueError(f"{path}: unsupported trajectory format v{version}")
    if state_dim != 6:
        raise ValueError(
            f"{path}: state_dim={state_dim}, reader supports only 6"
        )
    if version == 1:
        return None
    fp.seek(16)
    et0 = float(np.frombuffer(fp.read(8), dtype="<f8")[0])
    return None if np.isnan(et0) else et0


def read_trajectory(path: str | Path) -> np.ndarray:
    """Load a SPDYOUT_ binary into a structured NumPy array.

    Returns an `ndarray` with `len = N records` and `dtype = TRAJ_DTYPE`.
    Access columns by name (`arr["t"]`, `arr["x"]`, etc.) or convert to
    plain float64 columns via `arr.view(("<f8", 7))`. The time column
    counts from the file's own start; `read_trajectory_epoch` gives the
    absolute epoch of that start.
    """
    path = _resolve_path(path)
    with path.open("rb") as fp:
        _read_preamble(fp, path)
        return np.fromfile(fp, dtype=TRAJ_DTYPE)


def read_trajectory_epoch(path: str | Path) -> float | None:
    """ET (seconds past J2000 TDB) of t = 0 in a SPDYOUT_ binary, so that
    every record sits at ET = epoch + t. None when the file carries no
    epoch: format version 1, or a scenario without `et_start_s`."""
    path = _resolve_path(path)
    with path.open("rb") as fp:
        return _read_preamble(fp, path)
