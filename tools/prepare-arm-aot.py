#!/usr/bin/env python3
"""Preserve Mono ARM AOT code while deferring branch resolution to the linker.

GAS eagerly resolves .L local labels. Large AOT assemblies exceed the immediate
range of ARM branches; named hidden globals retain R_ARM_CALL/JUMP24 relocations
instead. These aliases are unique per assembly and do not change code layout.
Final linker layout/range checks remain mandatory.
"""
import argparse
import collections
import pathlib
import re

TARGET = r"(?:\.L[mp]_[0-9a-f]+|ut_[0-9]+|method_addresses)"
BRANCH = re.compile(r"^\s*(?:bl|b)\s+(" + TARGET + r")\s*$")
LABEL = re.compile(r"(?<![\w.])" + TARGET + r"(?![\w.])")
DEFINITION = re.compile(r"^(" + TARGET + r"):\s*$")
LOCAL = re.compile(r"^\s*\.local\s+(" + TARGET + r")\s*$")


def prepare(source, destination, assembly):
    if source.resolve() == destination.resolve():
        raise ValueError("Input and output paths must differ")
    if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", assembly):
        raise ValueError("Invalid assembly symbol prefix")
    targets = set()
    definitions = collections.Counter()
    with source.open() as stream:
        for line in stream:
            branch = BRANCH.match(line)
            if branch:
                targets.add(branch[1])
            definition = DEFINITION.match(line)
            if definition:
                definitions[definition[1]] += 1
    if not targets or any(definitions[t] != 1 for t in targets):
        raise ValueError("Expected uniquely defined Mono ARM branch targets")
    aliases = {t: assembly + "_aot_" + t.lstrip(".") for t in targets}
    with destination.open("w") as output:
        output.write(".syntax unified\n.arm\n")
        for target in sorted(aliases):
            alias = aliases[target]
            output.write(".global " + alias + "\n.hidden " + alias + "\n")
        with source.open() as stream:
            for line in stream:
                local = LOCAL.match(line)
                if local and local[1] in aliases:
                    continue
                output.write(LABEL.sub(lambda m: aliases.get(m[0], m[0]), line))
    return len(aliases)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=pathlib.Path)
    parser.add_argument("destination", type=pathlib.Path)
    parser.add_argument("assembly")
    args = parser.parse_args()
    print("    ARM branch relocation aliases:", prepare(args.source, args.destination, args.assembly))
