#!/usr/bin/env python3
"""Writes the MIDI test files of test/mergemf, and lists MIDI files.

  mkmid.py song <output>   a format 1 file of three tracks: names, a tempo,
                           notes in running status, a system exclusive
                           message, events at the same times in different
                           tracks, and the words of a .KAR file in the third
  mkmid.py bad <output>    a track whose data byte follows a meta event,
                           with no running status
  mkmid.py dump <file>     prints the header and each event of each track,
                           with its absolute time
"""
import struct
import sys


def vlq(n):
    b = [n & 0x7F]
    n >>= 7
    while n:
        b.append(0x80 | (n & 0x7F))
        n >>= 7
    return bytes(reversed(b))


def meta(t, data):
    return b'\xff' + bytes([t]) + vlq(len(data)) + data


EOT = meta(0x2F, b'')


def track(events):
    d = b''.join(vlq(dt) + ev for dt, ev in events)
    return b'MTrk' + struct.pack('>I', len(d)) + d


def midi(fmt, div, tracks):
    return (b'MThd' + struct.pack('>IHHH', 6, fmt, len(tracks), div) +
            b''.join(track(t) for t in tracks))


def song():
    conductor = [(0, meta(3, b'Song')), (0, meta(0x51, b'\x07\xa1\x20')),
                 (0, meta(1, b'conductor text')),
                 (96, meta(0x58, b'\x04\x02\x18\x08')), (0, EOT)]
    notes = [(0, meta(3, b'Piano')), (0, b'\xc0\x05'),
             (0, b'\x90\x3c\x40'), (48, b'\x3c\x00'), (0, b'\x3e\x40'),
             (48, b'\xf0\x03\x7e\x00\xf7'), (0, b'\x90\x3e\x00'),
             (0, b'\x40\x40'), (96, b'\x80\x40\x00'), (0, meta(6, b'mark')),
             (200, EOT)]
    words = [(0, meta(3, b'Words')), (0, meta(1, b'@KMIDI KARAOKE FILE')),
             (0, meta(1, b'Hel')), (48, meta(1, b'lo')),
             (0, b'\x91\x30\x40'), (48, meta(1, b'')), (0, meta(1, b'/world')),
             (0, meta(5, b'lyric')), (96, b'\x81\x30\x00'), (0, EOT)]
    return midi(1, 96, [conductor, notes, words])


def bad():
    return midi(1, 96, [[(0, meta(1, b'x')), (0, b'\x3c\x40'), (0, EOT)]])


def dump(data):
    fmt, ntrk, div = struct.unpack('>HHH', data[8:14])
    print('format %d tracks %d division %d' % (fmt, ntrk, div))
    p = 8 + struct.unpack('>I', data[4:8])[0]
    k = 0
    while p + 8 <= len(data):
        n = struct.unpack('>I', data[p + 4:p + 8])[0]
        body, p = data[p + 8:p + 8 + n], p + 8 + n
        print('track %d' % k)
        k += 1
        q = t = 0
        while q < len(body):
            d = 0
            while True:
                c = body[q]
                q += 1
                d = d << 7 | (c & 0x7F)
                if not c & 0x80:
                    break
            t += d
            start = q
            c = body[q]
            if c == 0xFF or c in (0xF0, 0xF7):
                q += 2 if c == 0xFF else 1
                ln = 0
                while True:
                    b = body[q]
                    q += 1
                    ln = ln << 7 | (b & 0x7F)
                    if not b & 0x80:
                        break
                q += ln
            else:
                if c & 0x80:
                    q += 1
                    st = c
                q += 1 if st & 0xF0 in (0xC0, 0xD0) else 2
            print('  %d %s' % (t, body[start:q].hex()))


if __name__ == '__main__':
    what, path = sys.argv[1], sys.argv[2]
    if what == 'dump':
        dump(open(path, 'rb').read())
    else:
        open(path, 'wb').write({'song': song, 'bad': bad}[what]())
