<div align="center">

<img src="logo_final.png" alt="GHOSTNET logo" width="140">

# GHOSTNET V2

### Exists only while powered.

An off-grid pop-up community and private encrypted messenger that lives entirely in the RAM of one tiny ESP8266.

`No internet` · `No app` · `No accounts` · `No saved history`

</div>

<!-- Add a screenshot: save it as screenshot.png, then uncomment the next line -->
<!-- ![GHOSTNET chat screen](screenshot.png) -->

---

## What is it?

Power up the board and it creates its own Wi-Fi network. Join it, open a browser, and talk in **Global** (everyone within reach of the board) or create **Private Phrase Rooms** alongside it. Pull the plug and everything vanishes from the board.

It started as a winter project with one question: how much of a messenger can fit inside a chip that costs less than a pizza?

## Features

| | |
|---|---|
| **Off-grid** | The board is the Wi-Fi, the server, and the chat |
| **Global chat** | One-tap public room (`Public: anyone here can read this`) — no phrase or invite needed |
| **Private rooms** | End-to-end encrypted rooms (ChaCha20 + HMAC-SHA256); create a new room freely or join an existing one with an invite code + shared phrase |
| **Ghost Poll** | Drop 2–4 option polls right inside chat with live red progress bars; 1 vote per seat, totals only, vanishes in 3 minutes |
| **Self-erasing** | Up to 32 messages stay in RAM for up to 30 minutes |
| **Hidden secrets** | Global `/boo` & `/blackout` effects, custom V2 themes & mini-game, and a multi-step treasure hunt |
| **Wipe button** | Press `FLASH` on the board to erase all messages, polls, members, and rooms |

## How it works

```
 Your browser               ESP8266                Friend's browser
 encrypt  ───────────►  scrambled text in RAM  ───────────►  decrypt
```

- **Global** is a shared local room for everyone connected to your board's Wi-Fi (not worldwide — there is no internet).
- **Private Rooms** encrypt messages and polls in your browser using your **room phrase**. To create a new private room, leave the invite code blank; to join an existing private room, get a single-use **invite code** and the **room phrase** from a member.

## Global Commands & Easter Eggs

In **Global** chat:
- `/boo` — sends a ghost flying across everyone's screen
- `/blackout` — dims everyone's screen for 5 seconds leaving only two red eyes (with anti-spam cooldown; tap anywhere to peek so nobody is locked out)
- `/help` — lists Global commands

GHOSTNET V2 also hides a multi-step **treasure hunt**, a hidden panel, and V2 themes/mini-game surprises for curious explorers (no spoilers here!).

## Quick start

You need an ESP8266 board (NodeMCU or Wemos D1 mini) and a USB cable.

1. Install the ESP8266 board package in the Arduino IDE or use Arduino Cloud.
2. Put `ghostnet_v2.ino` inside a folder named `ghostnet_v2` and **change `WIFI_PASS`**.
3. Upload to your board.
4. Join the `GHOSTNET` Wi-Fi and open `http://192.168.4.1`.
5. Tap **Join Global Chat** to jump straight into the public room, or switch to **Private Room** to host or join an encrypted room.

## Honest limits

- This is a hobby project. The encryption code has **not been audited**.
- The page is served over plain HTTP. Someone on the network who can tamper with traffic, or with the board, could steal your phrase.
- **Ghost Poll** enforces one vote per member seat and displays only totals, which is great for casual votes like *"pizza or momos?"* — not for serious elections (someone could rejoin on another seat, or board firmware could be modified).
- Anyone in a chat can screenshot or copy messages.
- About 8 Wi-Fi devices can connect at once.
- Do not rely on it for emergencies or for anyone's safety.

## Roadmap

- [x] Separate rooms with their own history (Global + Private phrase rooms)
- [x] Live ephemeral polls (Ghost Poll)
- [ ] Burn timer for each message
- [ ] Host panic button
- [ ] Two boards talking over ESP-NOW
- [ ] Multi-board mesh with ESP8266 and ESP32
- [ ] Optional, clearly labelled encrypted saving to SD card

## Use it responsibly

GHOSTNET is for lawful use only. No harassment, threats, hate, exploitation or scams. Follow the rules of the place where you run it.

---

<div align="center">

**Built small. Gone when unplugged.** 👻

</div>
