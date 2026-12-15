"""Offline multinomial Naive Bayes classifier for English and Norwegian support notes."""

import math
import re
import unicodedata
from collections import Counter


EXAMPLES = {
    "software": (
        "application software app program will not install after update",
        "outlook crashes and excel freezes when I open a document",
        "browser license login password error",
        "programvare app installere oppdatere programmet",
        "nettleser krasjer og programmet fryser på skjermen",
        "trenger hjelp med lisens innlogging og passord",
    ),
    "hardware": (
        "printer keyboard and screen not working",
        "battery will not charge with charger",
        "broken camera microphone monitor headset usb cable",
        "skriver tastatur og skjerm virker ikke",
        "batteri og lader er ødelagt",
        "kamera mikrofon styreflate harddisk fungerer ikke",
    ),
    "network": (
        "wifi internet connection drops when switching network",
        "vpn cannot connect through ethernet router",
        "dns firewall issue causes connectivity to disconnect",
        "trådløst nettverk internett virker ikke",
        "vpn tilkobling blir frakoblet fra ruter",
        "brannmur blokkerer nettverkstrafikk",
    ),
}
STOP_WORDS = set("a after and are at can cannot does for from I is it my not on the to when will with "
                 "å av det en er et fra hjelp i ikke jeg med og på som til trenger".casefold().split())


def _tokens(text: str) -> list[str]:
    text = unicodedata.normalize("NFKC", text).casefold()
    text = re.sub(r"\bwi[-‑– ]fi\b", "wifi", text)
    return [word for word in re.findall(r"[^\W\d_]+", text) if word not in STOP_WORDS]


COUNTS = {queue: Counter(_tokens(" ".join(samples))) for queue, samples in EXAMPLES.items()}
VOCABULARY = set().union(*(counts.keys() for counts in COUNTS.values()))
LOG_DENOMINATORS = {
    queue: math.log(sum(counts.values()) + len(VOCABULARY)) for queue, counts in COUNTS.items()
}


def classify_issue(note: str, recommended: str) -> str:
    words = set(_tokens(note)) & VOCABULARY
    suggestion = recommended if recommended in COUNTS else "general"
    if not words:
        return suggestion
    scores = sorted((
        (sum(math.log(counts[word] + 1) - LOG_DENOMINATORS[queue] for word in words)
         + (0.65 if queue == suggestion else 0), queue)
        for queue, counts in COUNTS.items()
    ), reverse=True)
    (score, predicted), (runner_up, _) = scores[:2]
    if suggestion != "general" and (len(words) < 2 or score - runner_up < 0.65):
        return suggestion
    if score - runner_up > 0.45:
        return predicted
    return suggestion
