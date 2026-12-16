#!/usr/bin/env python3
"""Module docstring
spanning lines."""
import os, sys                 # 1

class A(Base):                 # 1
    """Doc."""
    def f(self, x: int) -> int:   # 1
        if x: return 1         # 2
        elif x > 2:            # 1
            pass               # 1
        else:
            y = [1,
                 2]; z = 3     # 2
        s = '''not; a
        docstring'''           # 1
        try:                   # 1
            return x \
                + 1            # 1
        except E as e:         # 1
            raise              # 1
        finally:
            f = lambda q: q    # 1
