"""Path validation shared by the offline MCP setup tools."""

import argparse
import os
from pathlib import Path


def absolute_path(value: str) -> Path:
    path = Path(value)
    if not path.is_absolute():
        raise argparse.ArgumentTypeError("use an absolute path")
    return path


def add_model_arguments(parser):
    parser.add_argument("--cli", type=absolute_path, required=True,
                        help="absolute path to the SketchyUp CLI executable")
    parser.add_argument("--input", type=absolute_path, required=True,
                        help="absolute path to an existing native model")


def check_model_arguments(parser, args):
    if not args.cli.is_file() or not os.access(args.cli, os.X_OK):
        parser.error("--cli must name an existing executable file")
    if not args.input.is_file() or not os.access(args.input, os.R_OK):
        parser.error("--input must name a readable model file")
