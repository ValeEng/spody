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
"""SpOdy binary readers.

A small standalone library that turns the three on-disk artefacts
produced by `spody` into structured NumPy arrays. No Qt, no plotting --
designed to be used from notebooks, batch analysis scripts, and the
GUI alike.

Each binary has a 24-byte header (8-byte ASCII magic + four
little-endian uint32) followed by fixed-size records. The header
encodes a version and a payload value whose meaning depends on the
file kind:

    SPDYOUT_  payload = state dimension (6); version 2 keeps the ET of
              t = 0 in the two reserved words, as a double (NaN = none)
    SPDYACC_  payload = sizeof(ForceBreakdown) record in bytes (v4 432, v3 408, v2 384, v1 360)
    SPDYEVT_  payload = sizeof(EventRecord)   record in bytes  (80)
    SPDYUQM_  payload = record size in bytes (352), first reserved = N
    SPDYUQC_  payload = record size in bytes (64), first reserved = N

The on-disk format matches the C structs verbatim (no padding tricks
needed on x86_64 / aarch64) and is little-endian by definition; the
readers explicitly request `<` byte order so they behave the same on
any host.
"""

from .accel import (
    ACCEL_DTYPE,
    SPODY_FM_MAX_THIRD,
    read_accelerations,
)
from .events import (
    EVENT_DTYPE,
    EVENT_KIND_ALT_CROSSING,
    EVENT_KIND_ECLIPSE,
    EVENT_KIND_FINAL_STATE,
    EVENT_KIND_IMPACT,
    EVENT_KIND_INITIAL_STATE,
    read_events,
)
from .headers import (
    HEADER_BYTES,
    SPODY_ACC_MAGIC,
    SPODY_BIN_MAGIC,
    SPODY_EVT_MAGIC,
    read_header,
)
from .traj import TRAJ_DTYPE, read_trajectory, read_trajectory_epoch
from .uq import (
    SPODY_UQC_MAGIC,
    SPODY_UQM_MAGIC,
    UQ_CLOUDS_DTYPE,
    UQ_MOMENTS_DTYPE,
    read_uq_clouds,
    read_uq_moments,
)

__all__ = [
    "ACCEL_DTYPE", "EVENT_DTYPE", "TRAJ_DTYPE",
    "EVENT_KIND_ALT_CROSSING", "EVENT_KIND_ECLIPSE", "EVENT_KIND_IMPACT",
    "EVENT_KIND_INITIAL_STATE", "EVENT_KIND_FINAL_STATE",
    "HEADER_BYTES",
    "SPODY_ACC_MAGIC", "SPODY_BIN_MAGIC", "SPODY_EVT_MAGIC",
    "SPODY_FM_MAX_THIRD",
    "read_accelerations", "read_events", "read_header", "read_trajectory",
    "read_trajectory_epoch",
    "SPODY_UQM_MAGIC", "SPODY_UQC_MAGIC", "UQ_MOMENTS_DTYPE", "UQ_CLOUDS_DTYPE",
    "read_uq_moments", "read_uq_clouds",
]
