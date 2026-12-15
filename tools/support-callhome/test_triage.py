import unittest

from support_triage import classify_issue


class TriageTest(unittest.TestCase):
    def test_classifies_clear_english_and_norwegian_descriptions(self):
        cases = [
            ("The VPN drops when switching to WiFi", "auto", "network"),
            ("Batteri og lader er ødelagt", "software", "hardware"),
            ("Trenger hjelp med innlogging og passord", "hardware", "software"),
        ]
        for note, recommended, expected in cases:
            with self.subTest(note=note):
                self.assertEqual(expected, classify_issue(note, recommended))

    def test_uncertain_predictions_keep_the_recommendation_or_use_general(self):
        self.assertEqual("hardware", classify_issue("app or internet issue", "hardware"))
        self.assertEqual("general", classify_issue("app or internet issue", "auto"))
        self.assertEqual("general", classify_issue("Something went wrong", "auto"))
        self.assertEqual("software", classify_issue("", "software"))
