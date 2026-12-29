# PreToolUse hook (Bash, PowerShell): spusteni okenniho programu GLibpp.
# Pravidlo CLAUDE.md: pred spustenim okna se zeptat - krome stolniho pocitace
# s CUDA (COMPUTERNAME STOLAK), kde vlastnik spousteni povolil trvale
# (2026-12-23).
#  - Prikaz bez okenniho programu: hook nic nerozhoduje.
#  - Jinde nez na STOLAKu: vynuti dotaz.
#  - Na STOLAKu povoli jen HOLE spusteni: cely prikaz je jedno volani exe
#    reseni v x64\Debug|Release nebo skriptu verifier-gui s jednoduchymi
#    argumenty (prepinace, slova, cesty, cisla, retezce v uvozovkach bez
#    zavorek). Nic dalsiho v prikazu - zadne ; & | presmerovani, zavorky,
#    bloky {} ani @( ) - jinak hook nerozhoduje a plati bezne nastaveni.
# Delegovany agent okna nespousti (CLAUDE.md) - to hook nerozlisi, hlida brief.
import json
import os
import re
import sys

OKNA = r"(GLibpp|Auto|Krychle|Fontana|Kulicky|Tatry|Svet|Sablona)\.exe"
# kde se v prikazu objevi okenni program (i holym jmenem)
OKNO = re.compile(r"\b" + OKNA + r"\b|verify\.ps1", re.IGNORECASE)

# jeden argument: prepinac, slovo / cesta / cislo, nebo retezec v uvozovkach
# bez znaku, ktere by v PowerShellu nebo bashi spoustely dalsi kod
QUOTED = '"' + r"""[^"`$(){}@<>&|;\r\n]*""" + '"'
ARG = r"""(-{1,2}[A-Za-z][\w-]*|[\w.:\\/=,+-]+|""" + QUOTED + r"""(,""" + QUOTED + r""")*)"""
HOLE_SPUSTENI = re.compile(
    r"""^[ \t]*(&[ \t]*)?"?(\.[\\/])?(\.claude[\\/]skills[\\/]verifier-gui[\\/]verify\.ps1|x64[\\/](Debug|Release)[\\/]"""
    + OKNA + r""")"?([ \t]+""" + ARG + r""")*[ \t]*\Z""",
    re.IGNORECASE)

try:
    vstup = json.load(sys.stdin)
except ValueError:
    sys.exit(0)
prikaz = (vstup.get("tool_input") or {}).get("command") or ""
if not OKNO.search(prikaz):
    sys.exit(0)

if os.environ.get("COMPUTERNAME", "").upper() != "STOLAK":
    rozhodnuti = ("ask", "spusteni okna GLibpp - podle CLAUDE.md se pred kazdym spustenim zeptat")
elif "\n" not in prikaz and "\r" not in prikaz and HOLE_SPUSTENI.match(prikaz):
    rozhodnuti = ("allow", "STOLAK: vlastnik povolil spousteni oken bez dotazu (2026-12-23)")
else:
    sys.exit(0)   # cokoli navic v prikazu: rozhodne bezne nastaveni

print(json.dumps({"hookSpecificOutput": {
    "hookEventName": "PreToolUse",
    "permissionDecision": rozhodnuti[0],
    "permissionDecisionReason": rozhodnuti[1],
}}))
