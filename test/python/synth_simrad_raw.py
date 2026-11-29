#!/usr/bin/env python3
#--------------------------------------------------------------------
#    The MB-system:  synth_simrad_raw.py  29/11/2026
#
#    Copyright (c) 2026 by
#    Christian dos Santos Ferreira
#      MARUM
#      University of Bremen
#      Bremen Germany
#    David W. Caress (caress@mbari.org)
#      Monterey Bay Aquarium Research Institute
#      Moss Landing, California, USA
#    Dale N. Chayes
#      Center for Coastal and Ocean Mapping
#      University of New Hampshire
#      Durham, New Hampshire, USA
#
#    See README.md file for copying and redistribution conditions.
#--------------------------------------------------------------------
"""Synthetic Simrad/Kongsberg single beam echosounder *.raw files (format 177) for the
tests: an EK60 file (CON0, RAW0, NME0, a *.bot file with BOT0) and an EK80 file (XML0
Configuration, Environment and Parameter, FIL1, RAW3 with complex float32, complex
float16 and power samples, NME0, NME1, MRU0). The layouts follow echopype and pyEcholab
(ek_raw_parsers.py, simrad_parsers.py). Values are deterministic, so that the tests can
recompute them."""

import math
import os
import struct

T0 = 1700000000.0          # time of the first position (s since 1970)
NPINGS = 5
PING_DT = 1.0              # s between pings
PING_T0 = T0 + 0.5         # first ping, between two positions
LON0, LAT0 = 8.5, 54.0     # first position
DLON, DLAT = 1.0e-5, 2.0e-5  # per second
HEADING = 33.0
POWER_STEP = 10.0 * math.log10(2.0) / 256.0

# EK60 file
EK60_CHANNELS = [
    dict(id="GPT  38 kHz 009072056b0e 2-1 ES38B", frequency=38000.0, absorption=0.0098, count=400),
    dict(id="GPT 120 kHz 00907205a6d0 4-1 ES120-7C", frequency=120000.0, absorption=0.0261, count=300),
]
EK60_PULSE_TABLE = [0.000256, 0.000512, 0.001024, 0.002048, 0.004096]
EK60_GAIN_TABLE = [24.0, 25.0, 26.0, 26.5, 27.0]
EK60_SA_TABLE = [-0.5, -0.6, -0.7, -0.71, -0.72]
EK60_EBA = -20.6
EK60_ANGLE = dict(sensitivity=(21.97, 23.1), offset=(0.12, -0.08))  # alongship, athwartship
EK60_PULSE = 0.001          # nearest table entry 0.001024
EK60_INTERVAL = 0.000256
EK60_SOUNDSPEED = 1500.0
EK60_POWER = 1000.0
EK60_DRAFT = 5.5
EK60_NO_CH2 = 3            # ping without the second channel
EK60_HEAVE = 0.1           # RAW0 heave (m, positive down as recorded)


def ek60_bottom(ping, channel):
    """BOT0 depth below the surface (m) of a ping and channel."""
    return 50.0 + 0.5 * ping + 0.2 * channel


def power_index(ping, channel, k):
    """int16 power sample of RAW0/RAW3 power data: -106 .. -59 dB, as real received power."""
    return -9000 + (23 * k + 101 * ping + 500 * channel) % 4000


# EK80 file
EK80_ENV = dict(Depth=50.0, Acidity=8.0, Salinity=35.0, SoundSpeed=1495.5, Temperature=12.0)
EK80_WATER_LEVEL = 2.5
EK80_OFFSET_Z = 6.0
EK80_DRAFT = EK80_OFFSET_Z - EK80_WATER_LEVEL
EK80_HEAVE = 0.2           # MRU0 heave (m, positive down as recorded)
EK80_PULSE_TABLE = [0.000256, 0.000512, 0.001024, 0.002048, 0.004096]
EK80_CHANNELS = [
    # complex float32, 4 sectors, WBT with its impedance
    dict(id="WBT 999001-15 ES38-7", transceiver="WBT 999001", type="WBT", impedance=5400.0, frequency=38000.0,
         eba=-20.7, gain=[25.5, 26.0, 26.5, 26.6, 26.7], sa=[-0.1, -0.2, -0.3, -0.4, -0.5], data_type=0x408,
         angle=((22.0, 22.5), (0.05, -0.15)),
         pulse=0.001024, interval=0.000026, power=800.0, count=500, filters=True, slope=0.0349),
    # power and angle samples of a WBT
    dict(id="WBT 999002-15 ES120-7C", transceiver="WBT 999002", type="WBT", impedance=5400.0, frequency=120000.0,
         eba=-21.0, gain=[26.0, 26.5, 27.0, 27.1, 27.2], sa=[-0.2, -0.3, -0.4, -0.5, -0.6], data_type=0x3,
         angle=((18.0, 18.5), (-0.1, 0.2)),
         pulse=0.000512, interval=0.000016, power=250.0, count=600, filters=True, slope=0.0349),
    # power samples of a GPT
    dict(id="GPT 0090720b1234-1 ES200-7C", transceiver="GPT 0090720b1234", type="GPT", impedance=None,
         frequency=200000.0, eba=-20.5, gain=[27.0, 27.5, 27.6, 27.7, 27.8], sa=[-0.3, -0.35, -0.4, -0.45, -0.5],
         angle=((0, 0), (0, 0)),
         data_type=0x1, pulse=0.000256, interval=0.000064, power=100.0, count=200, filters=False, slope=0.0),
    # complex float16, 1 sector, no transceiver type (from the channel id) and no impedance
    dict(id="WBT HP 999004-1 12-16", transceiver="WBT HP 999004", type=None, impedance=None, frequency=12000.0,
         eba=-14.0, gain=[16.9, 18.2, 18.5, 18.5, 18.5], sa=[0.0, 0.0, 0.0, 0.0, 0.0], data_type=0x104,
         angle=((23.0, 23.0), (0, 0)),
         pulse=0.002048, interval=0.000171, power=2000.0, count=150, filters=True, slope=0.25),
]
EK80_FM_PING = NPINGS - 1   # the first channel transmits FM in this ping
EK80_FM = (34000.0, 45000.0)
# filter coefficients (re, im) and decimation of stage 1 (WBT) and stage 2 (pulse compression)
FILTER1 = ([(0.25, 0.0), (0.5, 0.05), (0.25, -0.05)], 6)
FILTER2 = ([(0.6, 0.0), (0.4, 0.1)], 2)
DPT_DEPTH, DPT_OFFSET = 40.0, 3.5   # DPT: below the transducer, offset to the waterline


def complex_sample(ping, channel, k, sector):
    """(re, im) of a complex sample."""
    a = 1.0e-3 * math.exp(-0.004 * k) * (1.0 + 0.1 * sector + 0.05 * channel) * (1.0 + 0.01 * ping)
    phase = 0.05 * k + 0.7 * sector + 0.3 * ping
    return a * math.cos(phase), a * math.sin(phase)


def ek80_time(ping):
    return PING_T0 + PING_DT * ping


def filetime(t):
    ticks = int(round((t + 11644473600.0) * 1.0e7))
    return ticks & 0xffffffff, ticks >> 32


def datagram(dtype, t, payload):
    low, high = filetime(t)
    body = dtype.encode("ascii") + struct.pack("<II", low, high) + payload
    return struct.pack("<i", len(body)) + body + struct.pack("<i", len(body))


def nmea(sentence):
    """$sentence*checksum with the right checksum."""
    sum_ = 0
    for ch in sentence:
        sum_ ^= ord(ch)
    return "$%s*%02X\r\n" % (sentence, sum_)


def lat_lon_fields(t):
    lon = LON0 + DLON * (t - T0)
    lat = LAT0 + DLAT * (t - T0)
    def dm(v, w):
        d = int(abs(v))
        return "%0*d%09.6f" % (w, d, (abs(v) - d) * 60.0)
    return dm(lat, 2), "N" if lat >= 0 else "S", dm(lon, 3), "E" if lon >= 0 else "W"


def gga(t, talker="GP", moving=True):
    la, ns, lo, ew = lat_lon_fields(t if moving else T0)
    return nmea("%sGGA,000000.00,%s,%s,%s,%s,1,10,0.9,10.0,M,40.0,M,," % (talker, la, ns, lo, ew))


def position(t):
    """Exact position (lon, lat) at time t."""
    return LON0 + DLON * (t - T0), LAT0 + DLAT * (t - T0)


def text(s, n):
    b = s.encode("latin-1")[:n]
    return b + b"\0" * (n - len(b))


def write_ek60(directory, name="synth_ek60-D20231114-T221320", moving=True):
    """The EK60 *.raw file and its *.bot file; returns the *.raw path. moving=False: the ship
    stays at the first position."""
    raw = os.path.join(directory, name + ".raw")
    bot = os.path.join(directory, name + ".bot")
    con0 = text("survey", 128) + text("transect", 128) + text("ER60", 128) + text("2.4.3", 30) + b"\0" * 98
    con0 += struct.pack("<i", len(EK60_CHANNELS))
    for c in EK60_CHANNELS:
        t = text(c["id"], 128) + struct.pack("<i", 1)
        t += struct.pack("<11f", c["frequency"], 25.0, EK60_EBA, 7.0, 7.0, *EK60_ANGLE["sensitivity"],
                         *EK60_ANGLE["offset"], 0.0, 0.0)
        t += struct.pack("<4f", 0.0, 0.0, 0.0, 0.0)
        t += struct.pack("<5f", *EK60_PULSE_TABLE) + b"\0" * 8
        t += struct.pack("<5f", *EK60_GAIN_TABLE) + b"\0" * 8
        t += struct.pack("<5f", *EK60_SA_TABLE) + b"\0" * 8
        t += text("070413", 16) + b"\0" * 28
        assert len(t) == 320
        con0 += t
    out = [datagram("CON0", T0, con0)]
    bots = [datagram("CON0", T0, con0)]
    for s in range(NPINGS + 2):
        t = T0 + s
        out.append(datagram("NME0", t, gga(t, moving=moving).encode("ascii")))
        out.append(datagram("NME0", t + 0.1, nmea("HEHDT,%.1f,T" % HEADING).encode("ascii")))
    # a sentence with a wrong checksum is not used
    out.insert(3, datagram("NME0", T0 + 0.2, b"$GPGGA,000000.00,0000.000000,N,00000.000000,E,1,10,0.9,10.0,M,40.0,M,,*00\r\n"))
    for p in range(NPINGS):
        t = PING_T0 + PING_DT * p
        for ci, c in enumerate(EK60_CHANNELS):
            if ci == 1 and p == EK60_NO_CH2:
                continue
            n = c["count"]
            payload = struct.pack("<hhf", ci + 1, 3, EK60_DRAFT) + struct.pack(
                "<12f", c["frequency"], EK60_POWER, EK60_PULSE, 2425.0, EK60_INTERVAL, EK60_SOUNDSPEED,
                c["absorption"], EK60_HEAVE, 1.0, -0.5, 10.0, 0.0)
            payload += struct.pack("<h", 0) + b"\0" * 6 + struct.pack("<ii", 0, n)
            assert len(payload) == 72
            payload += struct.pack("<%dh" % n, *[power_index(p, ci, k) for k in range(n)])
            payload += bytes((k * 7 + p) % 256 for k in range(2 * n))
            out.append(datagram("RAW0", t, payload))
        bots.append(datagram("BOT0", t, struct.pack("<I", len(EK60_CHANNELS)) +
                             struct.pack("<%dd" % len(EK60_CHANNELS),
                                         *[ek60_bottom(p, ci) for ci in range(len(EK60_CHANNELS))])))
        if p == 1:
            # a datagram whose trailing length is wrong: skipped, the reader finds the next one
            bad = datagram("TAG0", t + 0.1, b"annotation with a broken length")
            out.append(bad[:-4] + struct.pack("<i", 7))
    with open(raw, "wb") as f:
        f.write(b"".join(out))
    with open(bot, "wb") as f:
        f.write(b"".join(bots))
    return raw


def configuration_xml(for_echopype=False):
    parts = ['<?xml version="1.0" encoding="utf-8"?>\r\n<Configuration>\r\n',
             '  <Header Copyright="synthetic" ApplicationName="EK80" Version="21.15.1.0" FileFormatVersion="1.32" />\r\n',
             '  <Transceivers MergeOperation="AddNodeTree">\r\n']
    for c in EK80_CHANNELS:
        attrs = 'TransceiverName="%s" IPAddress="157.237.15.1" SerialNumber="%s"' % (c["transceiver"],
                                                                                  c["transceiver"].split()[-1])
        if c["type"] is not None or for_echopype:
            attrs += ' TransceiverType="%s"' % (c["type"] if c["type"] is not None else "WBT HP")
        if c["impedance"] is not None or for_echopype:
            attrs += ' Impedance="%g"' % (c["impedance"] if c["impedance"] is not None else 1000.0)
        parts.append('    <Transceiver %s>\r\n      <Channels>\r\n' % attrs)
        parts.append('        <Channel ChannelID="%s" ChannelIdShort="%s" MaxTxPowerTransceiver="4000" PulseDuration="%s" '
                     'PulseDurationFM="0.000512;0.001024;0.002048;0.004096;0.008192">\r\n'
                     % (c["id"], c["id"].split()[-1], ";".join("%g" % v for v in EK80_PULSE_TABLE)))
        name = c["id"].split()[-1]
        parts.append('          <Transducer TransducerName="%s" SerialNumber="100" Frequency="%g" FrequencyMinimum="%g" '
                     'FrequencyMaximum="%g" BeamType="1" EquivalentBeamAngle="%g" Gain="%s" SaCorrection="%s" '
                     'AngleSensitivityAlongship="%g" AngleSensitivityAthwartship="%g" AngleOffsetAlongship="%g" '
                     'AngleOffsetAthwartship="%g" '
                     'BeamWidthAlongship="7" BeamWidthAthwartship="7">\r\n'
                     '            <FrequencyPar Frequency="%d" Gain="%g" Impedance="75" Phase="0" BeamWidthAlongship="7" '
                     'BeamWidthAthwartship="7" AngleOffsetAlongship="0" AngleOffsetAthwartship="0" />\r\n'
                     '          </Transducer>\r\n'
                     % (name, c["frequency"], c["frequency"], c["frequency"], c["eba"],
                        ";".join("%g" % v for v in c["gain"]), ";".join("%g" % v for v in c["sa"]),
                        *c["angle"][0], *c["angle"][1], c["frequency"], c["gain"][2]))
        parts.append('        </Channel>\r\n      </Channels>\r\n    </Transceiver>\r\n')
    parts.append('  </Transceivers>\r\n  <Transducers MergeOperation="AddNodeTree">\r\n')
    for c in EK80_CHANNELS:
        name = c["id"].split()[-1]
        parts.append('    <Transducer TransducerName="%s" TransducerCustomName="%s Serial No: 100" '
                     'TransducerSerialNumber="100" TransducerOffsetX="1.5" TransducerOffsetY="0.5" '
                     'TransducerOffsetZ="%g" />\r\n' % (name, name, EK80_OFFSET_Z))
    parts.append('  </Transducers>\r\n</Configuration>\r\n')
    return "".join(parts)


def parameter_xml(c, fm=False):
    if fm:
        form = 'PulseForm="1" FrequencyStart="%g" FrequencyEnd="%g"' % EK80_FM
    else:
        form = 'PulseForm="0" Frequency="%g"' % c["frequency"]
    return ('<?xml version="1.0" encoding="utf-8"?>\r\n<Parameter>\r\n  <Channel ChannelID="%s" ChannelMode="0" %s '
            'PulseDuration="%g" SampleInterval="%g" TransmitPower="%g" Slope="%g" />\r\n</Parameter>\r\n'
            % (c["id"], form, c["pulse"], c["interval"], c["power"], c["slope"]))


def fil1(c, stage):
    coefficients, decimation = FILTER1 if stage == 1 else FILTER2
    payload = struct.pack("<h", stage) + b"\0\0" + text(c["id"], 128) + struct.pack("<hh", len(coefficients), decimation)
    for re_, im in coefficients:
        payload += struct.pack("<ff", re_, im)
    return payload


def write_ek80(directory, name="synth_ek80-D20231114-T221320", for_echopype=False):
    """The EK80 *.raw file; returns its path. for_echopype: a variant that echopype 0.12 reads,
    for checks outside the tests: every transceiver has an Impedance (1000 ohm where the
    channel gives none), a transceiver type and filters, and complex samples are float32
    (echopype misreads float16)."""
    raw = os.path.join(directory, name + ".raw")
    env = ('<?xml version="1.0" encoding="utf-8"?>\r\n<Environment %s WaterLevelDraft="%g" '
           'WaterLevelDraftIsManual="1">\r\n  <Transducer TransducerName="Unknown" SoundSpeed="1500" />\r\n'
           '</Environment>\r\n' % (" ".join('%s="%g"' % kv for kv in EK80_ENV.items()), EK80_WATER_LEVEL))
    out = [datagram("XML0", T0, configuration_xml(for_echopype).encode("utf-8")), datagram("XML0", T0, env.encode("utf-8"))]
    # an environment with only the sound speed keeps the other values
    out.append(datagram("XML0", T0, ('<?xml version="1.0" encoding="utf-8"?>\r\n<Environment SoundSpeed="%g" />\r\n'
                                     % EK80_ENV["SoundSpeed"]).encode("utf-8")))
    for c in EK80_CHANNELS:
        if c["filters"] or for_echopype:
            out.append(datagram("FIL1", T0, fil1(c, 1)))
            out.append(datagram("FIL1", T0, fil1(c, 2)))
    for s in range(NPINGS + 2):
        t = T0 + s
        if s % 2 == 0:
            out.append(datagram("NME0", t, gga(t).encode("ascii")))
        else:
            out.append(datagram("NME1", t, text("Serial port 1", 32) + gga(t, "IN").encode("ascii")))
        out.append(datagram("MRU0", t + 0.05, struct.pack("<4f", EK80_HEAVE, 1.5, -0.7, HEADING)))
    pings = []
    for p in range(NPINGS):
        t = ek80_time(p)
        for ci, c in enumerate(EK80_CHANNELS):
            fm = ci == 0 and p == EK80_FM_PING
            pings.append(datagram("XML0", t, parameter_xml(c, fm).encode("utf-8")))
            n = c["count"]
            data_type = (c["data_type"] & ~0x04) | 0x08 if for_echopype and c["data_type"] & 0x04 else c["data_type"]
            nsectors = data_type >> 8 if data_type & 0x0c else 0
            payload = text(c["id"], 128) + struct.pack("<h", data_type) + b"\0\0" + struct.pack("<ii", 0, n)
            if nsectors:
                fmt = "<f" if data_type & 0x08 else "<e"
                for k in range(n):
                    for j in range(nsectors):
                        re_, im = complex_sample(p, ci, k, j)
                        payload += struct.pack(fmt, re_) + struct.pack(fmt, im)
            else:
                payload += struct.pack("<%dh" % n, *[power_index(p, ci, k) for k in range(n)])
                if data_type & 2:
                    payload += bytes((k * 5 + p) % 256 for k in range(2 * n))
            pings.append(datagram("RAW3", t, payload))
        pings.append(datagram("NME0", t + 0.3, nmea("SDDPT,%.2f,%.2f" % (DPT_DEPTH + p, DPT_OFFSET)).encode("ascii")))
    # the configuration, environments and filters first, then all other datagrams in time order
    # (a stable sort keeps each parameter before its samples)
    head = 3 + 2 * sum(1 for c in EK80_CHANNELS if c["filters"] or for_echopype)
    rest = sorted(out[head:] + pings, key=lambda d: struct.unpack_from("<II", d, 8)[1] * 4294967296 +
                  struct.unpack_from("<II", d, 8)[0])
    with open(raw, "wb") as f:
        f.write(b"".join(out[:head] + rest))
    return raw


if __name__ == "__main__":
    import sys
    d = sys.argv[1] if len(sys.argv) > 1 else "."
    print(write_ek60(d))
    print(write_ek80(d))
