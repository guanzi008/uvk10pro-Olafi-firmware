#!/usr/bin/env python3
"""Compile the scalar equations in the pinned losehu SGP4 source for the 4 KiB F4 app."""
import math
import operator
import re
import struct
from pathlib import Path
from pycparser import c_ast as ast, c_parser

APP = Path(__file__).resolve().parents[1] / "App/apps/olafi_sat"
BINARY = {"+": "ADD", "-": "SUB", "*": "MUL", "/": "DIV", "<": "LT", ">=": "GE",
          "<=": "LE", "==": "EQ", "&&": "AND"}
POWERS = {2: "SQUARE", 3: "CUBE", 4: "FOURTH", 5: "FIFTH", 7: "SEVENTH", 8: "EIGHTH", 1.5: "THREE_HALVES",
          2/3: "TWO_THIRDS", -3.5: "NEG_SEVEN_HALVES"}
OPS = ("CONST STORE JUMP JZ END ADD SUB MUL DIV LT GE LE EQ AND NEG SQUARE CUBE FOURTH FIFTH SEVENTH EIGHTH "
       "THREE_HALVES TWO_THIRDS NEG_SEVEN_HALVES RAD SIN COS SQRT ATAN2 ABS FMOD").split()
INPUT = "drag inclination r_node_ascension eccentricity perigee_arg mean_anomaly rev_per_day minutes_since_epoch epoch_gmst latitude longitude height_km".split()
OUTPUT = "x y z dx dy dz azimuth elevation range rate plot_x plot_y".split()


class Compiler:
    def __init__(self):
        self.code = bytearray()
        self.slots = {name: n for n, name in enumerate(INPUT)}
        self.values = []
        self.defines = {"M_PI": math.pi}
        self.breaks = []

    def constant(self, e):
        if isinstance(e, ast.ID):
            return self.defines[e.name]
        if isinstance(e, ast.Constant):
            return float(e.value)
        if isinstance(e, ast.UnaryOp) and e.op == "-":
            return -self.constant(e.expr)
        if isinstance(e, ast.BinaryOp):
            return {"+": operator.add, "-": operator.sub, "/": operator.truediv,
                    "*": operator.mul}[e.op](self.constant(e.left), self.constant(e.right))
        raise KeyError()

    def op(self, name, *args):
        self.code.extend((192 + OPS.index(name), *args))

    def expr(self, e):
        try:
            v = self.constant(e)
        except KeyError:
            pass
        else:
            if v not in self.values:
                self.values.append(v)
            self.op("CONST", self.values.index(v))
            return
        if isinstance(e, (ast.ID, ast.StructRef)):
            self.code.append(self.slots[e.name if isinstance(e, ast.ID) else e.field.name])
        elif isinstance(e, ast.BinaryOp):
            self.expr(e.left)
            self.expr(e.right)
            self.op(BINARY[e.op])
        elif isinstance(e, ast.UnaryOp) and e.op == "-":
            self.expr(e.expr)
            self.op("NEG")
        elif isinstance(e, ast.FuncCall):
            name = e.name.name
            args = e.args.exprs
            if name == "pow":
                self.expr(args[0])
                self.op(POWERS[self.constant(args[1])])
            else:
                for arg in args:
                    self.expr(arg)
                self.op({"fabs": "ABS", "to_radians": "RAD"}.get(name, name.upper()))
        else:
            raise ValueError(type(e))

    def branch(self, op):
        self.op(op, 0, 0)
        return len(self.code)-2

    def target(self, addr, target=None):
        self.code[addr:addr+2] = struct.pack("<H", len(self.code) if target is None else target)

    def stmt(self, n):
        if isinstance(n, ast.Compound):
            for child in n.block_items:
                self.stmt(child)
        elif isinstance(n, ast.Decl):
            slot = self.slots.setdefault(n.name, len(self.slots))
            if n.init:
                self.expr(n.init)
                self.op("STORE", slot)
        elif isinstance(n, ast.Assignment):
            slot = self.slots[n.lvalue.name]
            if n.op != "=":
                self.code.append(slot)
            self.expr(n.rvalue)
            if n.op != "=":
                self.op(BINARY[n.op[0]])
            self.op("STORE", slot)
        elif isinstance(n, ast.If):
            self.expr(n.cond)
            miss = self.branch("JZ")
            self.stmt(n.iftrue)
            if n.iffalse:
                end = self.branch("JUMP")
                self.target(miss)
                self.stmt(n.iffalse)
                self.target(end)
            else:
                self.target(miss)
        elif isinstance(n, ast.For):
            self.stmt(n.init.decls[0])
            start = len(self.code)
            self.expr(n.cond)
            end = self.branch("JZ")
            self.stmt(n.stmt)
            self.code.append(self.slots[n.next.expr.name])
            self.expr(ast.Constant("int", "1"))
            self.op("ADD")
            self.op("STORE", self.slots[n.next.expr.name])
            self.target(self.branch("JUMP"), start)
            self.target(end)
            for branch in self.breaks:
                self.target(branch)
            self.breaks.clear()
        elif isinstance(n, ast.Break):
            self.breaks.append(self.branch("JUMP"))
        else:
            raise ValueError(type(n))


def main():
    source = (APP / "losehu/sgp.c").read_text()
    defs = source[source.index("static const double"):source.index("sgp_result sgp4")]
    body = source[source.index("    double i_0 ="):source.index("    vec M =")]
    source = re.sub(r"/\*.*?\*/", "", defs + "void solve(void) {\n" + body +
                    (APP / "look.inc").read_text() + "\n}", flags=re.S)
    c = Compiler()
    for node in c_parser.CParser().parse(source).ext:
        if isinstance(node, ast.FuncDef):
            c.stmt(node.body)
        else:
            c.defines[node.name] = c.constant(node.init)
    c.op("END")
    assert len(c.slots) <= 192 and len(c.code) < 65536
    (APP / "sgp4.ops").write_bytes(c.code)
    lines = ["/* Generated by tools/compile_olafi_orbit.py. */", "#pragma once",
             "enum { " + ", ".join("OP_" + n + "=" + str(i+192) for i,n in enumerate(OPS)) + " };",
             "enum { " + ", ".join("ORB_" + n.upper() + "=" + str(c.slots[n]) for n in INPUT+OUTPUT) +
             ", ORB_SLOTS=" + str(len(c.slots)) + ", ORB_BYTES=" + str(len(c.code)) + " };",
             "static const float orbit_constants[] = {" + ", ".join(float(v).hex()+"f" for v in c.values) + "};"]
    (APP / "orbit_program.h").write_text("\n".join(lines)+"\n")
    print(len(c.code), "bytes,", len(c.slots), "variables,", len(c.values), "constants")


if __name__ == "__main__":
    main()
