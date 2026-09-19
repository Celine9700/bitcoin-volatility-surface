"""The snapshot reader and the C++ surface together, on invented quotes."""
import math
from pathlib import Path
import sys

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import deribit
