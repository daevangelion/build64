# SPDX-License-Identifier: MIT
"""Bit-field records as docs/formats/src-map.md section 2 defines them: the
record is one little-endian integer; a field of width w at bit p is
(record >> p) AND (2^w - 1), two's complement when signed. Used by the Blood
extension records (blood_map.py) and sequence frames (blood_seq.py)."""
from collections import namedtuple

from .strict import SourceError


class BitRecord:
    def __init__(self, name, size, rows, zero=()):
        """rows: (bit, width, 's' or 'u', field) in bit order; they must tile
        the record's size * 8 bits. `zero` names the fields with no meaning
        (padding): a non-zero value there is unexplained data and fails."""
        at = 0
        for bit, width, sign, _field in rows:
            if bit != at or width < 1 or sign not in ('s', 'u'):
                raise AssertionError(f'{name}: field at bit {bit}, expected {at}')
            at += width
        if at != size * 8:
            raise AssertionError(f'{name}: fields cover {at} of {size * 8} bits')
        self.name = name
        self.size = size
        self.rows = tuple(rows)
        self.fields = tuple(row[3] for row in rows)
        unknown = set(zero) - set(self.fields)
        if unknown:
            raise AssertionError(f'{name}: no field {sorted(unknown)}')
        self.zero = tuple(zero)
        self.tuple = namedtuple(name, self.fields)
        self._decode = tuple((bit, (1 << width) - 1, (1 << (width - 1)) if sign == 's' else 0)
                             for bit, width, sign, _ in rows)
        self._zero_mask = sum(((1 << width) - 1) << bit for bit, width, _, field in rows if field in zero)

    def unpack(self, data, offset=0, label=''):
        raw = data[offset:offset + self.size]
        if len(raw) != self.size:
            raise SourceError(f'{label}{self.name}: {len(raw)} of {self.size} bytes')
        value = int.from_bytes(raw, 'little')
        if value & self._zero_mask:
            got = self.tuple._make((value >> bit) & mask for bit, mask, _ in self._decode)
            names = [field for field in self.zero if getattr(got, field)]
            raise SourceError(f'{label}{self.name}: non-zero padding {names}')
        out = []
        for bit, mask, sign in self._decode:
            field = (value >> bit) & mask
            if field & sign:
                field -= sign << 1
            out.append(field)
        return self.tuple._make(out)

    def pack(self, record):
        value = 0
        for (bit, width, sign, name), field in zip(self.rows, record):
            low, high = (-(1 << (width - 1)), (1 << (width - 1)) - 1) if sign == 's' else (0, (1 << width) - 1)
            if not low <= field <= high:
                raise ValueError(f'{self.name}.{name}: {field} outside {low}..{high}')
            value |= (field & ((1 << width) - 1)) << bit
        return value.to_bytes(self.size, 'little')

    def make(self, **values):
        return self.tuple(**{**dict.fromkeys(self.fields, 0), **values})

    def unpacked_size(self):
        """Bytes of the record as a struct of ordinary integers: each field
        but the padding in the smallest of 1, 2 or 4 bytes that holds its
        width, largest first (so no padding between fields), the total
        rounded up to the largest field's size."""
        sizes = [1 if width <= 8 else 2 if width <= 16 else 4
                 for _, width, _, field in self.rows if field not in self.zero]
        return -(-sum(sizes) // max(sizes)) * max(sizes)
