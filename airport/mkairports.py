#!/usr/bin/env python3
"""Makes airports.h, the AIRPORT app's table, from OurAirports' open data (public domain).

  git clone --depth 1 https://github.com/davidmegginson/ourairports-data
  python mkairports.py ourairports-data

Takes the airports OurAirports calls "large" that have an IATA code and at least one airband frequency. Prints what it left out.
Corrections go into the tables below, not into airports.h. Raise the app's version after a new run."""
import csv, os, re, sys, unicodedata
from collections import Counter, defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
NAME_MAX = 17                            # "PHX " and the city: 21 characters across the screen
COUNTRY_MAX = 17
MOST = 32                                # a bit for each frequency in the saved marks

# The names on the screen, in the order they are listed. At most 10 letters (large text), 9 in the list; the number is the place.
SERVICES = ['ATIS', 'WEATHER', 'VOLMET', 'CLEARANCE', 'CLNC/GND', 'GROUND', 'APRON', 'TOWER', 'TWR/CTAF', 'CTAF', 'APP/TWR', 'APPROACH',
            'APP/DEP', 'ARRIVAL', 'DIRECTOR', 'DEPARTURE', 'RADAR', 'PRECISION', 'TERMINAL', 'CENTER', 'INFO', 'RADIO', 'UNICOM',
            'OPS', 'EMERGENCY']
RANK = {n: i for i, n in enumerate(SERVICES)}
BROADCAST = 3                            # the first ones talk without a stop: not scanned unless marked

# What OurAirports' contributors wrote as the type (or, for the odd ones, type and description) -> our name. First match.
TYPES = [
    (r'^(ILS|VOR|VOT|SAB|ENG VOR|KOS VOR|.*\b(DME|ILS|VORTAC)\b)', None),
    (r'^VDF$|^(HANDLING|HAVAS|FBO|PVT|ACE|OPC|SERVICE|RESERVE|POST|ACP|MIL$|HEL$|UC$|MC$|D$|EBB|GTG|PTD)', None),
    (r'.*ATIS|HAMAD TERM INFO', 'ATIS'),
    (r'^(AWOS|ASOS|WXAS|WEATHER)', 'WEATHER'),
    (r'VOLMET|METEO', 'VOLMET'),
    (r'^(GCCD|GCD|GND/CDL)', 'CLNC/GND'),
    (r'^(CLD|CLNC|CLR|CLEARANCE|DEL$|DELIVERY|DLV|GOKCEN DLV|CDC|ACD|DCL|PFLT|DEL/TWR)', 'CLEARANCE'),
    (r'^(RMP|APRON|APR[SW]|APN|GTE|AC$|PAD$)', 'APRON'),
    (r'^(GND|GROUND|GRD|SMC|GMC|GOKCEN GND|RKT._GND)', 'GROUND'),
    (r'^(TWR/APP|APP/DEP/TWR|APPROACH / TOWER)', 'APP/TWR'),
    (r'^(TWR|TOWER|GOKCEN TWR|KING SHAKA INT|HAMAD TOWER|RKT._TWR|GMMD)', 'TOWER'),
    (r'^(CTAF|MF$)', 'CTAF'),
    (r'^(A/D|APP/DEP|APP/DEL)', 'APP/DEP'),
    (r'^(APP|APCH|DURBAN APP|RKT._APP|AP\d|DOHA APP|TRSA|STAR)', 'APPROACH'),
    (r'^ARR', 'ARRIVAL'),
    (r'^DIR', 'DIRECTOR'),
    (r'^(DEP|RKT._DEP|LEAVING)', 'DEPARTURE'),
    (r'^(RDR|RAD$|RADAR|ARSA|CLSB|DISTANCE RADAR)', 'RADAR'),
    (r'^GCA', 'PRECISION'),
    (r'^(TCA|TMA|TML)', 'TERMINAL'),
    (r'^(ACC|CNTR|CTR|CENTER|CCR|AREA C|CTRL|CONTROL|ARTC|FIA|OCEANIC|CAC|EAST$|WEST$|NORTH AREA|SOUTH AREA|PAL$)', 'CENTER'),
    (r'^(AFIS|INFO?$|FIS|FCC|AAS|VFR ADV)', 'INFO'),
    (r'^(RDO|RADIO|RCO|FSS|RFSS|A/G)', 'RADIO'),
    (r'^UNIC', 'UNICOM'),
    (r'^(OPS|FOC)', 'OPS'),
    (r'^(EMR|EMER|EMG|FIRE)', 'EMERGENCY'),
]
MERGE = [({'TOWER', 'CTAF'}, 'TWR/CTAF'), ({'APPROACH', 'TOWER'}, 'APP/TWR'), ({'APPROACH', 'DEPARTURE'}, 'APP/DEP'),
         ({'ARRIVAL', 'DEPARTURE'}, 'APP/DEP'), ({'APP/DEP', 'TOWER'}, 'APP/TWR'), ({'CLEARANCE', 'GROUND'}, 'CLNC/GND')]
# of two others on one frequency, the better known
FIRST = ['TWR/CTAF', 'APP/TWR', 'APP/DEP', 'CLNC/GND', 'ATIS', 'TOWER', 'GROUND', 'APPROACH', 'DEPARTURE', 'ARRIVAL', 'CLEARANCE', 'CTAF']

# Which one of several: three letters. 0 none, 1-18 a runway (R08: 08 and 26), then these
MARKS = ['N', 'S', 'E', 'W', 'NE', 'NW', 'SE', 'SW', 'ARR', 'DEP', 'FIN', 'ALT', 'VFR', 'UPR', 'LOW', 'EN', 'FR']
MARK_RE = [('NE', r'NORTH ?EAST|\bNE\b'), ('NW', r'NORTH ?WEST|\bNW\b'), ('SE', r'SOUTH ?EAST|\bSE\b'), ('SW', r'SOUTH ?WEST|\bSW\b'),
           ('ARR', r'\bARR(IVALS?|IVEL)?\b'), ('DEP', r'\bDEP(ARTURES?)?\b'), ('FIN', r'\bFINAL\b'),
           ('ALT', r'\bALTN?\b|SECONDARY|BACKUP'), ('VFR', r'\bVFR\b'), ('EN', r'ENGLISH|\(EN\)'), ('FR', r'FRENCH|\(FR\)'),
           ('N', r'\bNORTH\b|\(N\)|\bNRTH\b'), ('S', r'\bSOUTH\b|\(S\)|TWR S$'), ('E', r'\bEAST\b|\(E\)'), ('W', r'\bWEST\b|\(W\)'),
           ('UPR', r'\bUPPER\b'), ('LOW', r'\bLOW(ER)?\b')]
# a place's name, not a side of the airport: no mark from these
NOT_MARK = re.compile(r'NEW YORK|(SOUTH|NORTH|EAST|WEST)ERN|EAST MIDLANDS|WEST PALM|NORTH PACIFIC|SOUTH ?BEND|NORTH BAY|KEY WEST')

# The city people know, where OurAirports has the village the runway is in, a second name, or one too long
CITY = dict(x.split('=') for x in '''
BRU=Brussels;OST=Ostend;CGN=Cologne;FMO=Munster;LEJ=Leipzig;HHN=Frankfurt Hahn;PAD=Paderborn;FKB=Karlsruhe;KSF=Kassel;IOM=Isle of Man;
NCL=Newcastle;EDI=Edinburgh;LGW=London Gatwick;LHR=London Heathrow;STN=London Stansted;LTN=London Luton;LCY=London City;NOC=Knock;EVE=Harstad/Narvik;KRK=Krakow;WMI=Warsaw Modlin;WAW=Warsaw;NYO=Stockholm Skavsta;
ARN=Stockholm;PLZ=Port Elizabeth;MRU=Mauritius;LLW=Lilongwe;RUN=Reunion;SEZ=Mahe;FUE=Fuerteventura;LPA=Gran Canaria;ACE=Lanzarote;FNA=Freetown;
AGA=Agadir;OUD=Oujda;BEM=Beni Mellal;EUN=Laayoune;SID=Sal;BVC=Boa Vista;VXE=Sao Vicente;JRO=Kilimanjaro;DJE=Djerba;GJL=Jijel;TIA=Tirana;ECN=Nicosia Ercan;
ZAG=Zagreb;OVD=Asturias;MAH=Menorca;SCQ=Santiago;LYS=Lyon;MRS=Marseille;CDG=Paris;ORY=Paris Orly;LIL=Lille;BSL=Basel/Mulhouse;ATH=Athens;
EFL=Kefalonia;KGS=Kos;CFU=Corfu;CHQ=Chania;JTR=Santorini;MXP=Milan Malpensa;LIN=Milan Linate;BGY=Milan Bergamo;TRN=Turin;GOA=Genoa;TRS=Trieste;RMI=Rimini;
VRN=Verona;VCE=Venice;NAP=Naples;FLR=Florence;FCO=Rome Fiumicino;CIA=Rome Ciampino;LJU=Ljubljana;OSR=Ostrava;MLA=Malta;GRZ=Graz;KLU=Klagenfurt;BNX=Banja Luka;TZL=Tuzla;
OTP=Bucharest;ADB=Izmir;EDO=Balikesir;SAW=Istanbul Sabiha;ISL=Istanbul Ataturk;SKP=Skopje;RTB=Roatan;BJX=Leon/Guanajuato;SJD=Los Cabos;SJO=San Jose;SAL=San Salvador;
VRA=Varadero;RAR=Rarotonga;TRW=Tarawa;NOU=Noumea;HEA=Herat;BAH=Bahrain;HOF=Al Ahsa;DMM=Dammam;DWC=Dubai Al Maktoum;ISB=Islamabad;EBL=Erbil;RIY=Mukalla;
GUM=Guam;HNL=Honolulu;CXI=Christmas Is;TKK=Chuuk;ROR=Koror;KSA=Kosrae;MZG=Magong;HUN=Hualien;IBR=Ibaraki;KIX=Osaka Kansai;ITM=Osaka Itami;NGO=Nagoya;KCZ=Kochi;SDJ=Sendai;
NRT=Tokyo Narita;HND=Tokyo Haneda;YNY=Yangyang;ICN=Seoul Incheon;GMP=Seoul Gimpo;SFS=Subic Bay;CRK=Clark;LAO=Laoag;MNL=Manila;ILO=Iloilo;CEB=Cebu;TUC=Tucuman;JUJ=Jujuy;BRC=Bariloche;
IPC=Easter Island;ESM=Esmeraldas;LPB=La Paz;CAY=Cayenne;MVD=Montevideo;PMV=Margarita;PZO=Puerto Ordaz;ANU=Antigua;STT=St Thomas;UVF=St Lucia;AUA=Aruba;BON=Bonaire;
CUR=Curacao;TAB=Tobago;EIS=Tortola;BDA=Bermuda;UKK=Ust-Kamenogorsk;IKU=Issyk-Kul;KUT=Kutaisi;VVO=Vladivostok;IAR=Yaroslavl;PKC=Petropavlovsk-K;
KOS=Sihanoukville;IXB=Bagdogra;CGP=Chittagong;MFM=Macau;BWA=Bhairahawa;GOI=Goa Dabolim;HAQ=Hanimaadhoo;USM=Koh Samui;DPS=Denpasar Bali;DJJ=Jayapura;BDJ=Banjarmasin;
KNO=Medan;PDG=Padang;KUL=Kuala Lumpur;SZB=KL Subang;OEC=Oecusse;MCY=Sunshine Coast;AVV=Melbourne Avalon;CCK=Cocos Islands;NTL=Newcastle;XNN=Xining;JHG=Xishuangbanna;LXA=Lhasa;RKZ=Shigatse;
DKR=Dakar Yoff;JNB=Johannesburg;HLA=Jo'burg Lanseria;JFK=New York;LGA=New York;EWR=Newark;SWF=New York Stewart;IAH=Houston Bush;HOU=Houston Hobby;PIE=St Petersburg/FL;DFW=Dallas/Ft Worth;
PVD=Providence;ORD=Chicago O'Hare;MDW=Chicago Midway;IAD=Washington;DCA=Washington;BWI=Baltimore;CVG=Cincinnati;SDU=Rio Santos Dumont;GIG=Rio Galeao;CGH=Sao Paulo;GRU=Sao Paulo;
AEP=Buenos Aires;EZE=Buenos Aires;SVO=Moscow;DME=Moscow;VKO=Moscow;IKA=Tehran Khomeini;THR=Tehran Mehrabad;PEK=Beijing Capital;PKX=Beijing Daxing;PVG=Shanghai Pudong;SHA=Shanghai Hongqiao;
DMK=Bangkok;BKK=Bangkok;CGK=Jakarta;HLP=Jakarta Halim;DUS=Dusseldorf;FRA=Frankfurt;EMA=East Midlands;MSU=Maseru;KEF=Reykjavik;SIN=Singapore;TSA=Taipei Songshan;TPE=Taipei Taoyuan;ENU=Enugu;
DJT=West Palm Beach;CRD=C. Rivadavia;BWN=Bandar S. Begawan;TRV=Trivandrum;LRM=La Romana;NBO=Nairobi;RSW=Fort Myers;SNA=Santa Ana;TLV=Tel Aviv
'''.replace('\n', '').split(';') if x)
COUNTRY = {'CD': 'DR Congo', 'CG': 'Congo (Rep)', 'CF': 'Central Africa', 'VC': 'St Vincent', 'KN': 'St Kitts & Nevis', 'BQ': 'Carib. Netherl.',
           'VI': 'US Virgin Islands', 'VG': 'Brit. Virgin Is.', 'FM': 'Micronesia', 'MP': 'N Mariana Islands', 'PF': 'French Polynesia', 'TT': 'Trinidad & Tobago', 'DO': 'Dominican Rep.',
           'BA': 'Bosnia & Herz.', 'AE': 'UAE', 'ST': 'Sao Tome', 'CC': 'Cocos Islands', 'AG': 'Antigua & Barbuda', 'GQ': 'Equatorial Guinea', 'PG': 'Papua New Guinea',
           'TC': 'Turks & Caicos', 'MM': 'Myanmar', 'IO': 'Brit. Indian Oc.', 'FK': 'Falkland Islands', 'WF': 'Wallis & Futuna', 'BL': 'St Barthelemy',
           'SH': 'St Helena', 'CI': "Cote d'Ivoire", 'TL': 'Timor-Leste', 'US': 'United States', 'GB': 'United Kingdom', 'CV': 'Cabo Verde', 'SB': 'Solomon Islands',
           'MK': 'North Macedonia', 'PM': 'St Pierre & Miq.', 'LC': 'St Lucia', 'MF': 'St Martin', 'EH': 'Western Sahara'}


def ascii_up(s):
    s = s.translate(str.maketrans({'ł': 'l', 'Ł': 'L', 'ø': 'o', 'Ø': 'O', 'đ': 'd', 'Đ': 'D', 'ı': 'i', 'ß': 'ss', 'æ': 'ae', 'Æ': 'AE', 'ə': 'a', 'Ə': 'A',
                                  'þ': 'th', 'ð': 'd', 'œ': 'oe', '’': "'", '‘': "'", 'ʻ': "'", '–': '-', '—': '-'}))
    s = unicodedata.normalize('NFKD', s).encode('ascii', 'ignore').decode().upper()
    return re.sub(r'\s+', ' ', s).strip()


def short(s, n):
    return s if len(s) <= n else s[:n - 1].rstrip(" -/,'") + '.'


def city(a):
    c = CITY.get(a['iata_code'])
    if c is None:
        c = re.split(r'\s*[(,]|\s+/|/', a['municipality'])[0]
    return short(ascii_up(c), NAME_MAX)


def khz_of(text):
    """the channel's name in kHz, a multiple of 5. 121.72 and 121.77 are 121.725 and 121.775 with the last digit left out."""
    k = round(float(text) * 1000)
    if k % 25 in (20, 22):
        k += 25 - k % 25
    return round(k / 5) * 5


def service(r):
    t, d = r['type'].strip().upper(), r['description'].strip().upper()
    if t == 'MISC':
        return 'APRON' if re.search(r'APRON|RAMP', d) else 'EMERGENCY' if 'CRASH' in d else None
    if t == 'PMSV':                      # a forecaster who answers (military), unless it says it is a broadcast
        return 'VOLMET' if re.search('VOLMET|METEO', d) else 'INFO'
    for pat, name in TYPES:
        if re.match(pat, t):
            return name
    return '?'


def mark(r, name):
    s = NOT_MARK.sub(' ', (r['type'] + ' | ' + r['description']).upper())
    m = re.search(r'\b(\d\d)[LRC]?\s*[-/]\s*(\d\d)[LRC]?\b', s)
    if m and re.search(r'RWA?Y|RUNWAY|TWR|TOWER', s):
        a, b = sorted((int(m[1]), int(m[2])))
        if 1 <= a <= 18 and b == a + 18:
            return a
    for k, pat in MARK_RE:
        if re.search(pat, s):
            if (k == 'DEP' and name in ('DEPARTURE', 'APP/DEP', 'APP/TWR')) or (k == 'ARR' and name in ('ARRIVAL', 'APPROACH', 'APP/DEP')):
                continue
            return 19 + MARKS.index(k)
    return 0


def main(src):
    rd = lambda n: csv.DictReader(open(os.path.join(src, n), encoding='utf-8'))
    names = {r['code']: r['name'] for r in rd('countries.csv')}
    ap = {r['ident']: r for r in rd('airports.csv') if r['type'] == 'large_airport' and re.fullmatch(r'[A-Z]{3}', r['iata_code'])}
    fr, unknown, dropped = defaultdict(lambda: defaultdict(list)), Counter(), Counter()
    for r in rd('airport-frequencies.csv'):
        if r['airport_ident'] not in ap:
            continue
        try:
            k = khz_of(r['frequency_mhz'])
        except ValueError:
            dropped['no frequency'] += 1
            continue
        s = service(r)
        if s == '?':
            unknown[r['type'], r['description']] += 1
        elif not s:
            dropped['not air traffic control (' + r['type'] + ')'] += 1
        elif 118000 <= k < 137000 or (108000 <= k < 118000 and s == 'ATIS'):     # a VOR can carry the ATIS as well
            fr[r['airport_ident']][k].append((s, mark(r, s)))
        else:
            dropped['outside the airband'] += 1

    by, left, total = defaultdict(list), [], 0
    for i, a in ap.items():
        out = []
        for k, l in fr[i].items():
            have = {s for s, _ in l}
            one = next((n for both, n in MERGE if both <= have), None) or min(have, key=lambda s: (FIRST.index(s) if s in FIRST else 99, RANK[s]))
            out.append((RANK[one], k, next((m for s, m in l if m and (s == one or len(have) == 1)), 0)))
        out.sort()
        if not out:
            left.append(a)
            continue
        if len(out) > MOST:
            sys.exit('%s: %d frequencies, %d at most' % (a['iata_code'], len(out), MOST))
        total += len(out)
        by[a['iso_country']].append((a['iata_code'], city(a), out))

    rows = sorted((short(ascii_up(COUNTRY.get(c, names[c])), COUNTRY_MAX), c, sorted(l)) for c, l in by.items())
    at, count = 0, sum(len(l) for _, _, l in rows)
    o = ['/* Made by mkairports.py from OurAirports (https://ourairports.com/data/, public domain). Do not edit: see that file.',
         ' * %d airports in %d countries, %d frequencies. */' % (count, len(rows), total),
         '#ifndef AIRPORTS_H', '#define AIRPORTS_H', '', '#include <stdint.h>', '',
         '#define COUNTRIES  %du' % len(rows), '#define FREQS_MAX  %du' % max(len(f) for _, _, l in rows for _, _, f in l),
         '#define AIRPORTS_MAX %du' % max(len(l) for _, _, l in rows), '#define BROADCAST  %du                 /* the services before this one never stop talking */' % BROADCAST, '',
         '/* what a frequency is for */', 'static const char SERVICE[%d][10] = {' % len(SERVICES)]
    o += ['\t' + ' '.join('"%s",' % s for s in SERVICES[i:i + 8]) for i in range(0, len(SERVICES), 8)]
    o += ['};', 'enum { ' + ', '.join('S%d' % i for i in range(len(SERVICES))) + ' };', '',
          '/* which one of several: 0 none, 1-18 the runway (and the other end of it), 19 and on these */',
          'static const char MARK[%d][4] = { %s };' % (len(MARKS), ', '.join('"%s"' % m for m in MARKS)), '',
          '/* three bytes: kHz from 108 MHz in steps of 5 (13 bits), the service (5), the mark (6) */',
          '#define F(khz, s, m) (uint8_t)(((khz) - 108000) / 5 >> 5), (uint8_t)(((khz) - 108000) / 5 << 3 | (s) >> 2), (uint8_t)((s) << 6 | (m))', '',
          '/* airport after airport: the IATA code, how many frequencies, the city and a 0, the frequencies */', 'static const uint8_t AIRPORTS[] = {']
    table = []
    for name, c, l in rows:
        o.append('/* %s */' % name)
        table.append('\t{ "%s", %d, %d },' % (name, len(l), at))
        for code, town, f in l:
            lit = ''.join("'%s'," % ("\\'" if ch == "'" else ch) for ch in code)
            o.append('%s%d,%s0, /* %s %s */' % (lit, len(f), ''.join("'%s'," % ("\\'" if ch == "'" else ch) for ch in town), code, town))
            o.append('\t' + ' '.join('F(%d,%d,%d),' % (k, s, m) for s, k, m in f))
            at += 4 + len(town) + 1 + 3 * len(f)
    o += ['};', '', '/* name, airports, where the first one is in AIRPORTS */',
          'static const struct { char name[%d]; uint8_t n; uint16_t at; } COUNTRY[COUNTRIES] = {' % (COUNTRY_MAX + 1)] + table + ['};', '', '#endif', '']
    assert at < 65536 and len(MARKS) + 19 <= 64 and len(SERVICES) <= 32 and max(map(len, SERVICES)) <= 9
    open(os.path.join(HERE, 'airports.h'), 'w', encoding='ascii', newline='\n').write('\n'.join(o))
    print('%d airports, %d countries, %d frequencies, %d bytes of airports' % (count, len(rows), total, at))
    print('dropped:', dropped.most_common())
    print('not understood:', dict(unknown))
    print('no airband frequency (%d): %s' % (len(left), ' '.join(sorted(a['iata_code'] for a in left))))
    return rows


if __name__ == '__main__':
    main(sys.argv[1] if len(sys.argv) > 1 else 'ourairports-data')
