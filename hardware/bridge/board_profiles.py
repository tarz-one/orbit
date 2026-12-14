"""Reviewed desktop flash targets. Never accept firmware paths from the UI."""
from dataclasses import dataclass


@dataclass(frozen=True)
class Profile:
    model: str
    folder: str
    experimental: bool


DEFAULT = "ESP32-S3-Touch-AMOLED-1.43"
PROFILES = {p.model: p for p in (
    Profile(DEFAULT, "", False),
    Profile("ESP32-S3-Touch-AMOLED-1.75", "waveshare-1.75", True),
)}


def confirmed_profile(data):
    model = data.get("model")
    if not isinstance(model, str) or model not in PROFILES:
        raise ValueError("Confirm the exact Waveshare board model first.")
    profile = PROFILES[model]
    if profile.experimental and data.get("experimental") is not True:
        raise ValueError("Acknowledge the experimental firmware before flashing.")
    return profile
