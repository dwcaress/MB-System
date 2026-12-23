#!/usr/bin/env python3

"""Tests of the header lines in MGD77 text files (format 173).

The pings are those of the repository's test file, which has no header. The tests put
one in front of them as NOAA's description of the format has it
(https://www.ngdc.noaa.gov/mgg/dat/geodas/docs/mgd77.txt): 1920 characters in 24 lines
of 80, each with its number in the last two columns.
"""

import os
import re
import subprocess
import tempfile
import unittest

TESTDATA = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata')


def Header(squares='   0,'):
  """Returns 24 header lines. Line 17 goes on with the ten-degree squares of line 16."""
  text = {1: '4NBP0209 MGD77', 2: 'USA               Nathaniel B. Palmer  1SHIP',
          16: '16 ' + '3417,' * 15, 17: squares + '   0,' * 14}
  return [(text.get(i, '').ljust(78) + '%02d' % i).encode() for i in range(1, 25)]


class Mgd77HeaderTest(unittest.TestCase):

  def setUp(self):
    self.mbcopy = os.path.abspath('../../src/utilities/mbcopy')
    self.mbinfo = os.path.abspath('../../src/utilities/mbinfo')
    tmp = tempfile.TemporaryDirectory()
    self.addCleanup(tmp.cleanup)
    self.dir = tmp.name
    with open(os.path.join(TESTDATA, 'mb173/NBP0209.snipped.a77'), 'rb') as f:
      self.pings = f.read().splitlines()
    # mbcopy writes the numbers in another way than this file, for example with zeros in front.
    self.copied = self.Copy('pings.a77', self.pings)
    self.assertEqual(17, len(self.copied))

  def Run(self, *cmd):
    output = subprocess.check_output(cmd, stderr=subprocess.STDOUT, cwd=self.dir, timeout=60)
    return output.decode('latin-1')

  def Copy(self, name, records, mb_format=173, end=b'\r\n'):
    """Writes a file, copies it to format 173 and returns the lines of the copy without the comments."""
    with open(os.path.join(self.dir, name), 'wb') as f:
      f.write(b''.join(record + end for record in records))
    self.Run(self.mbcopy, '-F%d/173' % mb_format, '-I' + name, '-Ocopy_' + name)
    with open(os.path.join(self.dir, 'copy_' + name), 'rb') as f:
      return [line for line in f.read().splitlines() if not line.startswith(b'#')]

  def Count(self, name):
    """Returns the numbers of header lines and pings that mbinfo finds in a file."""
    output = self.Run(self.mbinfo, '-N', '-F173', '-I' + name)
    kinds = ('MB_DATA_HEADER', 'MB_DATA_DATA')
    found = [re.search(r'DN: (\d+) %s ' % kind, output) for kind in kinds]
    # mbinfo does not list a kind of record that the file does not have.
    return tuple(int(match.group(1)) if match else 0 for match in found)

  def testHeader(self):
    # Line 17 can look like a ping (3, 5) or like the first line of a header (1, 4).
    for squares in ('   0,', '1017,', '3517,', '5717,'):
      with self.subTest(squares=squares):
        lines = self.Copy('line.a77', Header(squares) + self.pings)
        self.assertEqual((24, 17), self.Count('line.a77'))
        self.assertEqual(Header(squares) + self.copied, lines)

  def testSeveralHeaders(self):
    lines = self.Copy('line.a77', 2 * (Header() + self.pings))
    self.assertEqual((48, 34), self.Count('line.a77'))
    self.assertEqual(2 * (Header() + self.copied), lines)

  def testHeaderFromFormat161(self):
    # Format 161 has the 1920 characters in 16 records of 120, and mbcopy makes 16 lines of them.
    text = b''.join(Header())
    header = [text[i:i + 120] for i in range(0, len(text), 120)]
    lines = self.Copy('line.mb161', header + self.pings, mb_format=161, end=b'')
    self.assertEqual(header + self.copied, lines)
    lines = self.Copy('line.a77', header + self.pings)
    self.assertEqual((16, 17), self.Count('line.a77'))
    self.assertEqual(header + self.copied, lines)

  def testShortHeader(self):
    # The header can be in a file of its own, and there are copies that have only its first 16
    # lines. The first ping ends a shorter header, also after a line 17 that looks like a ping.
    header = Header('5717,')
    for num in range(24):
      with self.subTest(num=num):
        lines = self.Copy('line.a77', header[:num] + self.pings)
        self.assertEqual((num, 17), self.Count('line.a77'))
        self.assertEqual(header[:num] + self.copied, lines)

  def testUnknownLines(self):
    # Header lines were filled up with blanks on the left. mbcopy leaves them out and goes on.
    lines = self.Copy('line.a77', [line.rjust(1940) for line in Header()[:16]] + self.pings)
    self.assertEqual(self.copied, lines)


if __name__ == '__main__':
  unittest.main()
