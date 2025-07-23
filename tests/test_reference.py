"""Check the C++ against the definition of an option price, integrated numerically.

The price is the discounted average payoff over the lognormal distribution of the final
price. This uses none of the closed formulas in the C++.
"""
import itertools
import math
from pathlib import Path
import subprocess

import numpy as np
import pytest

BUILD = Path(__file__).resolve().parent.parent / "build"
