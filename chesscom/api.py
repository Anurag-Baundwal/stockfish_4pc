"""API connection client for chess.com bot play."""

import requests
from urllib.parse import urljoin, quote
from requests.adapters import HTTPAdapter
from urllib3.util import Retry

MAIN_SERVER_URL = "https://variants.gcp-prod.chess.com/bot"
TEST_SERVER_URL = "https://variants.gcp-sandbox.chess-platform.com/bot/"

ENDPOINTS = {
    "arrow":  "?token={}&arrows={}",
    "chat":   "?token={}&chat={}",
    "clear":  "?token={}&arrows=clear",
    "play":   "?token={}&play={}",
    "resign": "?token={}&play=R",
    "stream": "?token={}&stream=1",
    "state":  "?token={}"
}

class Api:
  def __init__(self, url: str, token: str, bot_name: str = "?", version: str = "v1.0.0"):
    self.url = url
    self.token = token
    self.version = version
    self.session = requests.Session()
    
    # Configure retry logic for handling transient network drops
    retries = Retry(
        total=5,
        backoff_factor=0.1,
        status_forcelist=[500, 502, 503, 504],
        raise_on_status=False
    )
    self.session.mount('http://', HTTPAdapter(max_retries=retries))
    self.session.mount('https://', HTTPAdapter(max_retries=retries))
    
    # play= mutates the game despite using GET. Preserve the same session
    # and cookies but never let urllib3 silently replay a move.
    self.session.mount(urljoin(self.url, ENDPOINTS['play'].format(self.token, '')), HTTPAdapter(max_retries=0))
    self.set_user_agent(bot_name)

  def set_user_agent(self, user: str):
    headers = {
        "User-Agent": f"chesscom-bot/{self.version} user:{user}"
    }
    self.session.headers.update(headers)

  def api_get(self, path: str):
    url = urljoin(self.url, path)
    response = self.session.get(url, timeout=5)
    response.raise_for_status()
    return response.json()

  def get_state(self):
    return self.api_get(ENDPOINTS["state"].format(self.token))

  def clear_arrows(self):
    return self.api_get(ENDPOINTS["clear"].format(self.token))

  def arrow(self, data: str):
    return self.api_get(ENDPOINTS["arrow"].format(self.token, quote(str(data))))

  def play(self, move: str):
    return self.api_get(ENDPOINTS["play"].format(self.token, quote(str(move))))

  def chat(self, message: str):
    return self.api_get(ENDPOINTS["chat"].format(self.token, quote(str(message))))

  def resign(self):
    return self.api_get(ENDPOINTS["resign"].format(self.token))