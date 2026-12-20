"""Shared validation for the live Chat Completions protocol."""

import re


_IDENTIFIER = re.compile(r"[!-~]{1,256}")


def valid_identifier(value):
    return isinstance(value, str) and _IDENTIFIER.fullmatch(value) is not None
