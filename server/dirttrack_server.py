#!/usr/bin/env python3
"""A dedicated server for Dirt Track Racing, Dirt Track Racing 2 and Leadfoot: lobby, rooms and races, with a room for each game
that is always open.

    python3 dirttrack_server.py [server.ini]

It speaks MultiSlider 0.8, the protocol of Powerslide Remake, as the Powerslide server that it was made from does. Python 3.7 or
later, nothing to install.

Ports, all in server.ini: TCP and UDP 8810 (lobby), UDP 8710 (races), TCP 8090 (a page showing who is on). They differ from the
Powerslide server's, so that both can run on one machine.

 - The house rooms: the server is their host, picks the tracks in turn and starts when the players are ready. The computer's cars
   run on the machine of one of the players.
 - Each room is for one game, which its description ends with (#dtr1, #dtr2, #leadfoot).
 - Names, sizes and rates are limited, as it may face the internet. What a player sends to others is read, checked and
   written anew, so nobody's game gets to see anything but proper messages.
 - Players can be sent away or blocked:  sudo dirttrack  on the machine that it runs on.
"""
import asyncio
import codecs
import configparser
import html
import ipaddress
import json
import logging
import os
import random
import socket
import sys
import time
from collections import deque

LOG = logging.getLogger('dirttrack')
VERSION = '1.0'
EJECTED, JOINED, LEFT, NEW_HOST, CLOSED_BY_HOST = 1, 2, 4, 8, 16
REGULAR, RACE_TIME, RACE_TIME_AI, CHEATS = range(4)  # MultiplayerLobbyDataType
MAX_MESSAGE = 32 * 1024
WRONG = (ValueError, KeyError, TypeError, AttributeError, IndexError, OverflowError, RecursionError)  # what rubbish from outside may lead to
GAP = 0.05  # seconds between messages to one client
GAP_ANSWER = 0.35  # after an answer that the PC client waits for, as it looks only ten times a second
GAP_LOADING = 10  # after the start of a race, while the PC client loads the track and does not look at all



class Game:
    """One of the three, with the folders of its tracks and of its paint jobs, the latter by class of car."""

    def __init__(self, title, tracks, classes):
        self.title, self.tracks, self.classes = title, tracks, classes
        self.cars = {car: kind for kind, cars in classes.items() for car in cars}
        self.any = next(iter(self.cars))

    def car(self, value):
        return value if isinstance(value, str) and value in self.cars else self.any


GAMES = {
    'dtr1': Game('Dirt Track Racing', {
        'pm12': '34 Figure 8', 'pm10': '34 Raceway', 'oval_standard_3': 'Arlington Raceway', 'oval_standard_1': 'Aztec Speedway',
        'pm02': 'Bodin Valley Motor Raceway', 'pm04': 'Boyd Raceway', 'nyfig8': 'Brewerton Figure 8', 'ny': 'Brewerton Speedway',
        'bordertown': 'Can-Am Speedway', 'pm01': 'Creek County Raceway', 'pm06': 'Dodge County', 'tri_oval_3': 'Eagle Raceway',
        'oval_national': 'Eldon Raceway', 'pm07': 'Fairmont Speedway', 'd_oval_4': 'Green Speedway', 'pm09': 'Jackson Speedway',
        'd_oval_1': 'Kings Speedways', 'd_oval_2': 'Manzanita Speedway', 'oval_egg': 'Muskogee Speedway', 'nocksville': 'Nocks Hill',
        'oval_standard_2': 'North Texas Motor Speedway', 'oldero': 'Oldero Speedway', 'tri_oval_1': 'Paris Motor Speedway',
        'tri_oval_2': 'Roush Raceway', 'tri_oval_4': 'Shawano Speedway', 'pm08': 'Southern Iowa Speedway', 'local_oval_1': 'Stuart Raceway',
        'd_oval_3': 'Talledega Short Track', 'pm03': 'Thunder Alley', 'pm05': 'WaKeeney Speedway',
    }, {
        'pure stock': [
            '70 rio grande blue', '70 rio grande orange', '70 rio grande red', '70 rio grande silver', '70 rio grande yellow', 'jupiter blue',
            'jupiter gold', 'jupiter green', 'jupiter silver', 'jupiter vermillion', 'lightning black', 'lightning orange', 'lightning silver',
            'lightning violet', 'lightning yellow', 'lion bronze', 'lion cream yellow', 'lion vermillion', 'lion white', 'lion yellow', 'nile aqua',
            'nile cream yellow', 'nile orange', 'nile pink', 'nile white'],
        'production stock': [
            '73 rio grande black', '73 rio grande blue', '73 rio grande red', '73 rio grande silver', '73 rio grande violet', 'grand daddy black',
            'grand daddy blue', 'grand daddy red', 'grand daddy silver', 'grand daddy yellow', 'hammerhead blue', 'hammerhead orange',
            'hammerhead red', 'hammerhead violet', 'hammerhead yellow', 'mars gt blue', 'mars gt green', 'mars gt red', 'mars gt silver',
            'mars gt yellow', 'se 1000 blue', 'se 1000 green', 'se 1000 red', 'se 1000 silver', 'se 1000 yellow'],
        'late model': [
            'centaur 1', 'centaur 2', 'centaur 3', 'centaur 4', 'centaur 5', 'formula 1', 'formula 2', 'formula 3', 'formula 4', 'formula 5',
            'mars 1', 'mars 2', 'mars 3', 'mars 4', 'mars 5', 'rio grande 1', 'rio grande 2', 'rio grande 3', 'rio grande 4', 'rio grande 5',
            'solar 1', 'solar 2', 'solar 3', 'solar 4', 'solar 5', 'stallion 1', 'stallion 2', 'stallion 3', 'stallion 4', 'stallion 5',
            'supercam 1', 'supercam 2', 'supercam 3', 'supercam 4', 'supercam 5', 'zues 1', 'zues 2', 'zues 3', 'zues 4', 'zues 5'],
    }),
    'dtr2': Game('Dirt Track Racing 2', {
        '41street': '41st Street', 'bloomington': 'Bloomington', 'dtr2eagle': 'Eagle', 'harrison_county': 'Harrison County', 'dtr2husets': "Huset's",
        'knoxville': 'Knoxville', 'parkside': 'Parkside', 'jefferson': 'Peakview', 'rodeo_raceway': 'Rodeo', 'southcentral': 'South Central',
        'thunderbird': 'Spindale', 'dtr2terrehaute': 'Terre Haute', 'weaver_park': 'Weaver Park', 'williamsgrove': 'Williams Grove',
    }, {
        'Late Model': [
            'lmcamaro1', 'lmcamaro2', 'lmcamaro3', 'lmcamaro4', 'lmfirebird1', 'lmfirebird2', 'lmfirebird3', 'lmfirebird4', 'lmmontecarlo1',
            'lmmontecarlo2', 'lmmontecarlo3', 'lmmontecarlo4', 'lmmustang1', 'lmmustang2', 'lmmustang3', 'lmmustang4', 'lmthunderbird1',
            'lmthunderbird2', 'lmthunderbird3', 'lmthunderbird4'],
        'Concept Modified': [
            'm11', 'm12', 'm13', 'm14', 'm21', 'm22', 'm23', 'm24', 'm31', 'm32', 'm33', 'm34', 'm41', 'm42', 'm43', 'm44', 'm51', 'm52', 'm53',
            'm54'],
        'Pro Stock': [
            'scamaro1', 'scamaro2', 'scamaro3', 'scamaro4', 'scharger1', 'scharger2', 'scharger3', 'scharger4', 'schevelle1', 'schevelle2',
            'schevelle3', 'schevelle4', 'smontecarlo1', 'smontecarlo2', 'smontecarlo3', 'smontecarlo4', 'smustang1', 'smustang2', 'smustang3',
            'smustang4'],
    }),
    'leadfoot': Game('Leadfoot', {
        'wigglywack_texas_stadium': 'Bevan Stadium', 'texas_stadium_horse_shoe': 'Bracken Bowl', 'texas_stadium': 'Davidson Dome',
        'show_l_bottle_neck': 'Francis Field', 'oval_texas_stadium': 'Hewitt Raceway', 'yzstadium': 'Leadfoot Stadium',
        'muzman_stadium_track1': 'Murray Stadium', 'eastside_show_ground': 'Pate Field', 'fig8_show_ground': 'Ratbag Raceway',
        'grimey_stadium_track1': 'Star Dome', 'show_ground': 'Strelan Park', 'superdome_track_pm01': 'Superdome',
    }, {
        'lite': [
            'ace green', 'black jack', 'blue sand', 'dark', 'dune', 'frost bite', 'fury', 'gecko', 'hell raiser', 'high tide', 'ice', 'jetstream',
            'joy', 'juicy o', 'lemon', 'mandarin', 'redback', 'redline', 'skitz', 'sunburst', 'sunset', 'velvet', 'vig', 'wasp'],
        'truck': [
            'burn', 'buster', 'copperhead', 'fatigue', 'finch', 'flame', 'gila monster', 'goanna', 'gopher', 'grizzly', 'hawk', 'ignite', 'impact',
            'jumpin jai', 'landmark', 'lightning', 'mudslide', 'night dog', 'ratbag', 'rattlesnake', 'razor', 'red wolf', 'ripple', 'shock', 'slick',
            'spectrum', 'terrain', 'twinkster', 'wave'],
    }),
}
GRID = 16
LEVELS = {'novice': 0, 'advanced': 1, 'expert': 2, 'insane': 3}
DEFAULTS = {
    'name': 'Dirt Track Server', 'address': '0.0.0.0', 'lobby_port': '8810', 'race_port': '8710', 'page_port': '8090',
    'max_players': '64', 'max_rooms': '32', 'games': ', '.join(GAMES), 'finish_within': '120', 'laps': '4', 'bots': '9', 'bot_level': 'novice',
    'house_rooms': '4', 'state_dir': '', **{'tracks_' + tag: '' for tag in GAMES}}


def pack(kind, side='Frontend', **fields):
    return dict({'jsonClass': side + 'Message$' + kind}, **fields)


def text(message):
    return json.dumps(message, separators=(',', ':'), ensure_ascii=False)


def clean(value, limit=24):
    """A name as it may be shown, or '' if there is nothing left of it."""
    if not isinstance(value, str):
        return ''
    return ''.join(c for c in value if c.isprintable()).strip()[:limit]


def clock(seconds):
    return '%d:%05.2f' % (seconds // 60, seconds % 60) if 0 < seconds < 9999 else '--'


def number(value, low, high, other=0):
    """A number within these bounds, or the other one."""
    good = isinstance(value, (int, float)) and not isinstance(value, bool) and low <= value <= high  # false for NaN as well
    return value if good else other


def checked_words(data, game):
    """What a player tells the room, with only what belongs there, or None."""
    data = json.loads(data)
    kind = data.get('type')
    if kind not in range(4) or isinstance(kind, bool):
        return None
    if kind != REGULAR:
        return {'type': int(kind), 'totalTime': number(data.get('totalTime'), 0, 99999, 9999.0), 'bestTime': number(data.get('bestTime'), 0, 99999, 9999.0),
                'characterName': game.car(data.get('characterName'))}
    track = data.get('trackName')
    out = {'type': REGULAR, 'isReady': data.get('isReady') is True, 'characterName': game.car(data.get('characterName')),
           'playerMessage': clean(data.get('playerMessage'), 200), 'trackName': track if isinstance(track, str) and track in game.tracks else '',
           'aiCount': int(number(data.get('aiCount'), 0, GRID - 1)), 'aiStrength': int(number(data.get('aiStrength'), 0, 4)), 'lapsCount': int(number(data.get('lapsCount'), 0, 99))}
    if data.get('drives') is True:
        out['drives'] = True
    return out


def checked_race(data, names, game):
    """The start of a race in a player's own room."""
    data = json.loads(data)
    people = [{'name': p['name'], 'cartype': game.car(p.get('cartype'))} for p in data['humandata'][:GRID] if p.get('name') in names]
    field = [{'cartype': game.car(c.get('cartype'))} for c in data.get('aidata', [])[:max(0, GRID - len(names))]]
    host = data['hostinfo']
    return {'humandata': people, 'aidata': field, 'hostinfo': {
        'trackName': host['trackName'] if host.get('trackName') in list(game.tracks) else next(iter(game.tracks)),
        'aiStrength': int(number(host.get('aiStrength'), 0, 4)), 'lapsCount': int(number(host.get('lapsCount'), 1, 99, 3))}}


PLACE = dict({k: 1e5 for k in 'x y z velx vely velz lappos'.split()}, velangx=1e7, velangy=1e7, velangz=1e7, rotx=2, roty=2, rotz=2, rotw=2, steering=10)


def checked_place(car):
    """Where a car is, or None if that can't be."""
    out = {'timestamp': int(car['timestamp'])}
    if not 0 <= out['timestamp'] < 1 << 53:
        return None
    for key, most in PLACE.items():
        value = car.get(key, 1 if key == 'rotw' else 0)
        if isinstance(value, bool) or not isinstance(value, (int, float)) or not -most <= value <= most:
            return None
        out[key] = value
    out.update(lap=int(number(car.get('lap'), 0, 1000)), isAcc=car.get('isAcc') is True, isBrake=car.get('isBrake') is True)
    return out


class Purse:
    """So much at once, and so much a second after that."""

    def __init__(self, most, rate):
        self.most, self.rate, self.left, self.at = most, rate, most, time.monotonic()

    def pay(self):
        now = time.monotonic()
        self.left, self.at = min(self.most, self.left + (now - self.at) * self.rate), now
        if self.left < 1:
            return False
        self.left -= 1
        return True


class Purses:
    """One for each address, and forgotten when there are too many of them."""

    def __init__(self, most, rate):
        self.kind, self.all = (most, rate), {}

    def pay(self, address):
        if address not in self.all:
            if len(self.all) > 5000:
                self.all = {a: p for a, p in self.all.items() if time.monotonic() - p.at < p.most / p.rate}
                if len(self.all) > 5000:
                    return False
            self.all[address] = Purse(*self.kind)
        return self.all[address].pay()


class Client:
    """One connection to the lobby."""

    def __init__(self, server, reader, writer):
        self.server, self.reader, self.writer = server, reader, writer
        self.ip = writer.get_extra_info('peername')[0]
        self.name, self.room = '', None
        self.ready, self.character, self.told = False, '', ''
        self.outgoing = asyncio.Queue(200)
        self.spoke = deque(maxlen=120)

    def send(self, message, gap=GAP):
        try:
            self.outgoing.put_nowait((message if isinstance(message, str) else text(message), gap))
        except asyncio.QueueFull:
            self.writer.close()

    async def write_all(self):
        while True:
            message, gap = await self.outgoing.get()
            self.writer.write(message.encode())
            await self.writer.drain()
            await asyncio.sleep(gap)

    async def run(self):
        sender = asyncio.ensure_future(self.write_all())
        self.send(pack('Greeting', serverName='MultiSlider', verMajor=0, verMinor=8, verRevision=0), GAP_ANSWER)
        decoder, waiting, parts, letters = json.JSONDecoder(), '', 0, codecs.getincrementaldecoder('utf-8')('replace')
        try:
            while True:
                # Whoever is in a room may be silent. All others have come to go into one.
                data = await (self.reader.read(16384) if self.room else asyncio.wait_for(self.reader.read(16384), 120))
                if not data:
                    break
                # Messages follow each other with nothing between, and one may come in parts.
                waiting += letters.decode(data)
                while waiting:
                    waiting = waiting.lstrip()
                    if not waiting:
                        break
                    if waiting[0] != '{':
                        raise ValueError('not a message')
                    try:
                        message, end = decoder.raw_decode(waiting)
                    except ValueError:
                        parts += 1
                        if len(waiting) > MAX_MESSAGE or parts > 100:
                            raise
                        break
                    waiting, parts = waiting[end:], 0
                    self.limit()
                    self.handle(message)
        except WRONG as error:
            LOG.info('%s (%s) sent something wrong: %s', self.name or 'someone', self.ip, clean(str(error), 80))
        except (ConnectionError, OSError, asyncio.TimeoutError):
            pass
        finally:
            sender.cancel()
            if self.room:
                self.room.leave(self)
            self.writer.close()

    def limit(self):
        now = time.monotonic()
        if len(self.spoke) == self.spoke.maxlen and now - self.spoke[0] < 4:
            raise ValueError('too many messages')
        self.spoke.append(now)

    def handle(self, message):
        kind = str(message.get('jsonClass', '')).rpartition('$')[2]
        if kind == 'Envelop':
            if self.room and message.get('roomName') == self.room.name:
                self.room.handle(self, json.loads(message['data']))
        elif kind == 'CreateRoom':
            self.create(message)
        elif kind == 'JoinRoom':
            room = self.server.rooms.get(message.get('roomName'))
            name = clean(message.get('playerName'))
            if self.room or not room or not name:
                self.send('SUCK')
            else:
                room.join(self, name)
        elif kind == 'CloseRoom':
            if self.room and self.room.players[0] is self and not self.room.house:
                self.room.close()
        else:
            raise ValueError('unknown message ' + kind[:40])

    def create(self, message):
        name, room = clean(message.get('playerName')), clean(message.get('roomName'), 32)
        if room in self.server.rooms:
            self.send('ROOM')
        elif self.room or not name or not room or len(self.server.rooms) >= self.server.max_rooms:
            self.send('SUCK')
        else:
            made = Room(self.server, room, clean(message.get('description'), 64), int(message['playersLimit']),
                        int(message['playersReserved']), clean(message.get('userParam'), 64))
            self.server.rooms[room] = made
            self.name, self.room = name, made
            made.players.append(self)
            LOG.info('%s opened the room "%s"', name, room)
            self.send(made.info(), GAP_ANSWER)


class Room:
    house = False

    def __init__(self, server, name, description, limit, reserved, user=''):
        self.server, self.name, self.description, self.user = server, name, description, user
        self.limit, self.reserved = max(1, min(limit, GRID)), max(0, min(reserved, GRID - 1))
        self.players, self.session = [], None
        tag = description.rpartition('#')[2]
        self.game = GAMES[tag if tag in GAMES else 'dtr1']

    @property
    def host(self):
        return self.players[0].name if self.players else ''

    def info(self, players=True):
        info = {'name': self.name, 'host': self.host, 'description': self.description, 'playersLimit': self.limit,
                'playersReserved': self.reserved, 'playersNumber': len(self.players), 'userParam': self.user}
        if players:
            info['players'] = [p.name for p in self.players]
        return info

    def listed(self):
        """What the list of rooms shows."""
        return self.info(False)

    def tell(self, message, but=None, gap=GAP):
        for player in self.players:
            if player is not but:
                player.send(message, gap)

    def update(self, who, flags, but=None):
        self.tell(pack('Update', room=self.info(), data='', sender=who, toSelf=but is None, flags=flags), but)

    def join(self, client, name):
        if len(self.players) >= self.limit - self.reserved:
            client.send('FULL')
        elif any(p.name == name for p in self.players) or name == self.host:
            client.send('NAME')
        else:
            client.name, client.room, client.ready, client.told, client.drives = name, self, False, '', False
            self.players.append(client)
            LOG.info('%s joined "%s", %d there', name, self.name, len(self.players))
            client.send(self.info(), GAP_ANSWER)
            self.update(name, JOINED, client)
            # What the others said before the newcomer came: their cars, and whether they are ready.
            for player in self.players:
                if player.told and player is not client:
                    client.send(pack('Message', sender=player.name, data=player.told, toSelf=False))

    def leave(self, client):
        if client not in self.players:
            return
        led = self.players[0] is client
        self.players.remove(client)
        client.room = None
        LOG.info('%s left "%s", %d there', client.name, self.name, len(self.players))
        if self.session:
            self.session.quit(client.name)
        if self.players or self.house:
            self.update(client.name, LEFT | (NEW_HOST if led and not self.house else 0))
        else:
            self.server.rooms.pop(self.name, None)

    def words(self, words):
        """The server says something to everybody here."""
        self.tell(pack('Message', sender='SERVER', data=text({
            'type': REGULAR, 'isReady': False, 'characterName': self.game.any, 'playerMessage': words, 'trackName': '',
            'aiCount': 0, 'aiStrength': 0, 'lapsCount': 0}), toSelf=False))

    def close(self):
        for player in self.players:
            player.send(pack('Ejected', flags=EJECTED | CLOSED_BY_HOST))
            player.room = None
        self.players = []
        self.server.rooms.pop(self.name, None)

    def said(self, client, data):
        """What a player tells the others: chat, readiness, a finished race."""
        kind = data.get('type')
        if kind == REGULAR:
            client.ready = data.get('isReady') is True
            client.drives = data.get('drives') is True  # can run the computer's cars for the others
            client.character = self.game.car(data.get('characterName'))
            client.told = text(dict(data, playerMessage=''))[:1000]
        elif kind == RACE_TIME and self.session:
            self.session.finished(client.name)
            self.server.finished(self, client, float(data.get('totalTime', 0)), float(data.get('bestTime', 0)))

    def handle(self, client, message):
        kind = str(message.get('jsonClass', '')).rpartition('$')[2]
        leads = self.players[0] is client and not self.house
        if kind == 'Message':
            try:
                data = checked_words(message['data'], self.game)
            except WRONG:
                data = None
            if data:
                self.tell(pack('Message', sender=client.name, data=text(data), toSelf=bool(message.get('toSelf'))),
                          None if message.get('toSelf') else client)
                self.said(client, data)
        elif kind == 'LeaveRoom':
            self.leave(client)
        elif kind == 'StartSession' and leads:
            self.start(text(checked_race(message['data'], [p.name for p in self.players], self.game)))
        elif kind == 'EjectPlayer' and leads:
            for player in self.players[1:]:
                if player.name == message.get('playerName'):
                    player.send(pack('Ejected', flags=EJECTED))
                    self.leave(player)
                    break
        elif kind == 'Reconfigure' and leads:
            limit, reserved = max(1, min(int(message['playersLimit']), GRID)), max(0, int(message['playersReserved']))
            if len(self.players) > limit - reserved:
                client.send(pack('ReconfigureSuck'))
            else:
                self.limit, self.reserved = limit, reserved
                self.tell(pack('ReconfigureSucc', room=self.info()))

    def start(self, data, driver=None):
        if self.session:
            self.session.end()
        self.session = self.server.new_session(self)
        self.session.driver = driver or self.host
        for player in self.players:
            player.ready = False
            player.told = player.told.replace('"isReady":true', '"isReady":false')
        LOG.info('race in "%s": %s', self.name, ', '.join(p.name for p in self.players))
        self.tell(pack('SessionStarted', ip=self.server.address, port=self.server.race_port, name=self.name,
                       id=self.session.number, data=data), gap=GAP_LOADING)


class HouseRoom(Room):
    """Always open. The server is its host but no player, so nobody sees a car for it."""
    house = True
    host = 'SERVER'

    def __init__(self, server, name, tag, tracks, laps, bots, level):
        self.bots, self.level = max(0, min(bots, GRID - 1)), level if level in LEVELS else 'novice'
        super().__init__(server, name, 'Always open%s #%s' % (', %d computer cars' % self.bots if self.bots else '', tag), GRID, 0)
        self.tag, self.tracks, self.laps = tag, tracks, laps
        self.at, self.starts, self.told, self.idle = 0, None, None, None

    @property
    def open(self):
        """Whoever comes in now is in the next race, and need not sit through another."""
        return not self.session and len(self.players) < self.limit

    def listed(self):
        """New versions of the game show the first word in place of the host, which is always the server here."""
        return dict(self.info(False), description='%s. %s' % ('Racing' if self.session else 'Waiting' if self.players else 'Open', self.description))

    @property
    def track(self):
        return self.tracks[self.at % len(self.tracks)]

    def next(self):
        return 'Next: %s, %d lap%s' % (self.game.tracks[self.track], self.laps, 's' if self.laps > 1 else '')

    def computers(self):
        """How many of the places go to the computer's cars. They make room for players."""
        return min(self.bots, GRID - len(self.players)) if self.driver() else 0

    def driver(self):
        """The one whose machine drives them: who has been here longest and has a version that can."""
        return next((p for p in self.players if p.drives), None)

    def announce(self, words=''):
        data = text({'type': REGULAR, 'isReady': True, 'characterName': self.game.any, 'playerMessage': words, 'trackName': self.track,
                     'aiCount': self.computers(), 'aiStrength': LEVELS[self.level], 'lapsCount': self.laps})
        self.tell(pack('Message', sender=self.host, data=data, toSelf=False))

    def join(self, client, name):
        super().join(client, name)
        if client.room is self:
            if self.session:
                self.announce('A race is on. You are in the next one.')
            self.announce(self.next())

    def said(self, client, data):
        super().said(client, data)
        words = str(data.get('playerMessage', '')).strip().lower()
        if words == '!skip' and not self.session:
            self.at += 1
            self.starts = None
            self.announce(self.next())

    def tick(self, now):
        """Four times a second. Everybody ready starts it in 5 seconds. Otherwise with the computer's cars it takes one, without
        them half of the players, and 20 seconds, as some may not find the button."""
        ready = sum(p.ready for p in self.players)
        enough = ready if self.computers() else len(self.players) > 1 and ready * 2 >= len(self.players)
        if self.session or not ready or not enough:
            if self.starts and self.players and not self.session:
                self.announce('Waiting for players to be ready')
            if ready and not enough and not self.session and self.told != 'more':
                self.told = 'more'
                self.announce('Waiting for another player')
            self.starts = None
            return
        wait = 5 if ready == len(self.players) else 20
        if self.starts is None or self.starts > now + wait:
            self.starts, self.told = now + wait, None
        left = int(self.starts - now + 0.99)
        if left != self.told and (left in (20, 10) or left <= 5):
            self.told = left
            if left > 0:
                self.announce('Starting in %d' % left)
        if now >= self.starts:
            self.starts = None
            driver, level, field = self.driver(), LEVELS[self.level], []
            if self.computers():
                # Cars of the same class as the players', then others if those are not enough.
                taken, kinds = [p.character for p in self.players], {self.game.cars[p.character] for p in self.players if p.character}
                free = [c for c in self.game.cars if c not in taken]
                random.shuffle(free)
                field = sorted(free, key=lambda c: self.game.cars[c] not in kinds)[:self.computers()]
                random.shuffle(field)
            race = {'humandata': [{'name': p.name, 'cartype': self.game.car(p.character)} for p in self.players], 'aidata': [{'cartype': c} for c in field],
                    'hostinfo': {'trackName': self.track, 'aiStrength': level, 'lapsCount': self.laps}}
            if field:
                race['hostinfo']['driver'] = driver.name
            self.start(text(race), driver.name if field else None)
            self.at += 1


class Racer:
    __slots__ = ('address', 'stamp', 'data', 'heard', 'push', 'purse')

    def __init__(self, address, push):
        self.address, self.stamp, self.data, self.heard, self.push = address, 0, '', time.monotonic(), push
        self.purse = Purse(200, 100)  # they send 20 a second


class Session:
    """A race. Every player sends where their car is and gets back where all are."""

    def __init__(self, server, room, number):
        self.server, self.room, self.number = server, room, number
        self.racers = {p.name: None for p in room.players}
        self.ips = {p.name: p.ip for p in room.players}
        self.gone = set()
        self.shared, self.shared_stamp = '', 0
        self.driver, self.cars = room.host, []  # who sends the computer's cars, and the last word on each of them
        self.running, self.made, self.beat = False, time.monotonic(), 0
        self.over = False
        self.done, self.first = set(), None  # who has finished, and when the first of them did

    def send(self, racer, message):
        if racer:
            self.server.races.sendto((message if isinstance(message, str) else text(message)).encode(), racer.address)

    def tell(self, message, but=None):
        for racer in self.racers.values():
            if racer is not but:
                self.send(racer, message)

    def go(self):
        self.running = True
        self.tell(pack('Start', 'Backend'))

    def state(self):
        now = time.monotonic()
        players = [{'name': n, 'data': r.data, 'timestamp': r.stamp, 'weak': now - r.heard > 5, 'alive': True} if r else
                   {'name': n, 'data': '', 'timestamp': 0, 'weak': False, 'alive': False} for n, r in self.racers.items()]
        return pack('SessionState', 'Backend', data=text(players), sharedData=self.shared, sharedTimestamp=self.shared_stamp)

    def merged(self, cars):
        """They come a few at a time, the others empty. Those who ask seldom get all of them."""
        if len(cars) != len(self.cars):
            self.cars = [{}] * len(cars)
        self.cars = [new or old for new, old in zip(cars, self.cars)]
        return text(self.cars)

    def handle(self, message, address):
        kind = str(message.get('jsonClass', '')).rpartition('$')[2]
        if kind == 'ClockSync':
            racer = self.known(address)
            if racer and racer.purse.pay():
                answer = text(pack('ClockSync', 'Backend', id=int(message['id']), requestTime=int(message['requestTime']),
                                   responseTime=int(time.time() * 1000))).encode()
                # The PC client stops with an error if this takes less than a millisecond.
                asyncio.get_event_loop().call_later(0.003, self.server.races.sendto, answer, address)
            return
        name = message.get('sender' if kind == 'Message' else 'playerName')
        if name not in self.racers or name in self.gone or address[0] != self.ips[name]:
            return
        racer = self.racers[name]
        if kind == 'Ready':
            if racer is None:
                racer = self.racers[name] = Racer(address, message.get('push') is True)
            racer.address, racer.heard = address, time.monotonic()
            if self.running:
                self.send(racer, pack('Start', 'Backend'))
            elif all(r or n in self.gone for n, r in self.racers.items()):
                self.go()
            else:
                self.send(racer, 'SUCC')
            return
        if racer is None or racer.address != address or not racer.purse.pay():
            return
        racer.heard = time.monotonic()
        if not self.running:
            return
        if kind == 'Update':
            stamp = int(message['timestamp'])
            if stamp <= racer.stamp:
                return
            if not 0 < stamp < 1 << 53:
                return
            car, cars = checked_place(json.loads(message['data'])) if message.get('data') else {}, None
            if car is None:
                return
            # The computer's cars. Only the one who drives them may speak for them.
            if name == self.driver and message.get('sharedData'):
                cars = [checked_place(c) if c else {} for c in json.loads(message['sharedData'])[:GRID]]
                if None in cars:
                    cars = None
            racer.stamp, racer.data = stamp, text(car) if car else ''
            shared = text(cars) if cars else ''
            if shared:
                self.shared, self.shared_stamp = self.merged(cars), stamp
            # Consoles ask to be sent each car as it moves, in a small packet. The PC client gets everything as an answer.
            car = None
            for other in self.racers.values():
                if other and other.push and other is not racer:
                    car = car or text(pack('Car', 'Backend', name=name, timestamp=stamp, data=racer.data))
                    self.send(other, car)
                    if shared:
                        self.send(other, pack('SessionState', 'Backend', data='[]', sharedData=shared, sharedTimestamp=stamp))
            if not racer.push:
                self.send(racer, self.state())
        elif kind == 'Quit':
            self.quit(name)

    def known(self, address):
        return next((r for r in self.racers.values() if r and r.address == address), None)

    def quit(self, name):
        if name not in self.racers or name in self.gone:
            return
        self.gone.add(name)
        self.racers[name] = None
        self.tell(pack('Quit', 'Backend', playerName=name))
        if name == self.driver and self.shared and name not in self.done and len(self.gone) < len(self.racers) and not self.over:
            # The computer's cars have gone with it, that is no race any more.
            self.over = True
            self.call_off()
            asyncio.get_event_loop().call_later(1.5, self.room.words, 'The host has left the session')
            return
        if len(self.gone) == len(self.racers):
            self.end()
        elif not self.running and all(r or n in self.gone for n, r in self.racers.items()):
            self.go()

    def finished(self, name):
        self.done.add(name)
        self.first = self.first or time.monotonic()

    def out_of_time(self):
        """In the house room nobody can hold up the next race: the server is its host, and calls it a day."""
        self.call_off()

    def call_off(self):
        LOG.info('race in "%s" called off for %s', self.room.name, ', '.join(n for n in self.racers if n not in self.gone))
        slow = [(n, r) for n, r in self.racers.items() if r]
        for name, racer in slow:
            self.quit(name)
            self.send(racer, pack('Quit', 'Backend', playerName=name))
            # A console goes back to the room by itself. The PC version would drive on, and be in the way of the next race.
            for player in self.room.players[:]:
                if player.name == name and not racer.push and name not in self.done:
                    player.send(pack('Ejected', flags=EJECTED))
                    self.room.leave(player)

    def tick(self, now):
        if self.first and self.room.house and now - self.first > self.server.finish_within:
            self.out_of_time()
            return
        if not self.running:
            if now - self.made > 20:
                for name in [n for n, r in self.racers.items() if r is None and n not in self.gone]:
                    LOG.info('%s was never ready for the race', name)
                    self.quit(name)
            return
        for name in [n for n, r in self.racers.items() if r and now - r.heard > 60]:
            LOG.info('nothing from %s for a minute', name)
            self.quit(name)
        if now - self.beat >= 2:
            self.beat = now
            self.tell(pack('KeepAlive', 'Backend', playerName='', timestamp=int(time.time() * 1000)))

    def end(self):
        self.server.sessions.pop(self.number, None)
        if self.room.session is self:
            self.room.session = None
            LOG.info('race in "%s" is over', self.room.name)
            if self.room.house and self.room.players:
                self.room.announce(self.room.next())


class LobbyDatagrams(asyncio.DatagramProtocol):
    """Asks for the list of rooms, also from a 360 looking for a server on its own network."""

    def __init__(self, server):
        self.server = server
        # The answer is far longer than the question, and the sender's address can be a lie. Nobody gets much of it unasked.
        self.purses, self.all = Purses(6, 2), Purse(200, 100)

    def connection_made(self, transport):
        self.transport = transport

    def datagram_received(self, data, address):
        if len(data) < 256 and b'GetRooms' in data and address[1] > 1023 and not self.server.shut_out(address[0]) and self.purses.pay(address[0]) and self.all.pay():
            rooms = sorted(self.server.rooms.values(), key=lambda r: (not r.house, r.house and not r.open, r.name))
            # Kept small: the PC client reads one datagram.
            self.transport.sendto(text([r.listed() for r in rooms[:32]]).encode(), address)


class RaceDatagrams(asyncio.DatagramProtocol):
    def __init__(self, server):
        self.server = server

    def datagram_received(self, data, address):
        if len(data) > MAX_MESSAGE:
            return
        try:
            outer = json.loads(data)
            session = self.server.sessions.get(int(outer['sessionId']))
            if session:
                session.handle(json.loads(outer['data']), address)
        except WRONG:
            pass


class Server:
    def __init__(self, settings):
        s = settings
        self.name, self.address = s['name'], s['address']
        self.lobby_port, self.race_port, self.page_port = (int(s[k]) for k in ('lobby_port', 'race_port', 'page_port'))
        self.max_players, self.max_rooms = int(s['max_players']), int(s['max_rooms'])
        self.finish_within = max(20, int(s['finish_within']))
        self.rooms, self.sessions, self.clients = {}, {}, set()
        self.since = time.time()
        self.newcomers, self.pages = Purses(20, 0.5), 0
        self.results = deque(maxlen=20)
        self.state_dir = s['state_dir'] or os.environ.get('STATE_DIRECTORY', '.')
        self.best, self.blocked, self.away = self.kept('best_laps.json'), self.kept('blocked.json'), {}
        self.house_limit = max(1, min(int(s['house_rooms']), 10))
        self.games = {}
        for tag in [t.strip().lower() for t in s['games'].split(',') if t.strip()]:
            if tag not in GAMES:
                sys.exit('server.ini: unknown game %s. The games are: %s' % (tag, ', '.join(GAMES)))
            tracks = [t.strip().lower() for t in s['tracks_' + tag].split(',') if t.strip()]
            unknown = [t for t in tracks if t not in GAMES[tag].tracks]
            if unknown:
                sys.exit('server.ini: unknown track %s. Those of %s are:\n%s' % (', '.join(unknown), GAMES[tag].title, ', '.join(GAMES[tag].tracks)))
            if not tracks:
                tracks = list(GAMES[tag].tracks)
                random.Random(7).shuffle(tracks)
            self.games[tag] = (tracks, max(1, min(int(s['laps']), 10)), int(s['bots']), s['bot_level'].strip().lower())
            self.open_house(tag, GAMES[tag].title)

    def kept(self, name):
        try:
            with open(os.path.join(self.state_dir, name)) as f:
                kept = json.load(f)
            return kept if isinstance(kept, dict) else {}
        except (OSError, ValueError):
            return {}

    def keep(self, name, what):
        path = os.path.join(self.state_dir, name)
        try:
            with open(path + '.new', 'w') as f:
                json.dump(what, f)
            os.replace(path + '.new', path)
            return True
        except OSError as error:
            LOG.warning('%s not saved: %s', name, error)
            return False

    # ---- what the owner may do, see tell_server

    def shut_out(self, ip):
        return ip in self.blocked or self.away.get(ip, (0,))[0] > time.monotonic()

    def people(self):
        """Everybody's name, address, connection and room."""
        return [(c.name or '-', c.ip, c.writer, c.room) for c in self.clients]

    def order(self, words):
        what, who = words[0].lower() if words else 'list', ' '.join(words[1:]).strip()
        if what == 'list':
            lines = ['%-24s %-15s  %s' % (name, ip, room.name + (', racing' if room.session else '') if room else 'not in a room') for name, ip, _, room in self.people()]
            lines = lines or ['Nobody is on.']
            if self.blocked:
                lines += ['', 'Blocked:'] + ['%-24s %-15s  since %s' % (name, ip, when) for ip, (name, when) in self.blocked.items()]
            return '\n'.join(lines)
        if what not in ('kick', 'block', 'unblock') or not who:
            return ('dirttrack                     who is on, and who is blocked\ndirttrack kick NAME           send a player away for ten minutes\n'
                    'dirttrack block NAME          keep a player out for good. An address works too\ndirttrack unblock NAME        let them in again')
        if what == 'unblock':
            found = [ip for ip, (name, _) in self.blocked.items() if who.lower() in (name.lower(), ip)]
            for ip in found:
                del self.blocked[ip]
            sent = [ip for ip, (_, name) in self.away.items() if who.lower() in (name.lower(), ip)]
            for ip in found + sent:
                self.away.pop(ip, None)
            return ('%s may come in again.' % who if self.keep('blocked.json', self.blocked) else 'That could not be saved.') if found or sent else 'Nobody by that name is blocked.'
        found = {ip: name for name, ip, _, _ in self.people() if who.lower() in (name.lower(), ip)}
        if not found and what == 'block':
            try:
                found = {str(ipaddress.IPv4Address(who)): '-'}
            except ValueError:
                pass
        if not found:
            return 'Nobody by that name is on. Try:  dirttrack list'
        answer = []
        for ip, name in found.items():
            if what == 'block':
                self.blocked[ip] = name, time.strftime('%d %b %Y')
                answer.append('%s (%s) is blocked.' % (name, ip))
            else:
                self.away[ip] = time.monotonic() + 600, name
                answer.append('%s (%s) is out for ten minutes.' % (name, ip))
            others = [n for n, i, _, _ in self.people() if i == ip and n != name]
            if others:
                answer.append('At the same address, and out as well: ' + ', '.join(others))
            if ipaddress.ip_address(ip).is_private:
                answer.append('That is an address in your own network. If your router gives it to visitors from outside, it stands for all of them.')
            for _, i, writer, _ in self.people():
                if i == ip:
                    writer.close()
            LOG.info('%s: %s (%s)', what, name, ip)
        if what == 'block' and not self.keep('blocked.json', self.blocked):
            answer.append('It could not be saved, and ends when the server restarts.')
        return '\n'.join(answer)

    async def orders(self, reader, writer):
        try:
            line = await asyncio.wait_for(reader.readline(), 5)
            writer.write((self.order(line.decode('utf-8', 'replace').split()) + '\n').encode())
            await writer.drain()
        except (asyncio.TimeoutError, OSError, ValueError):
            pass
        finally:
            writer.close()

    def open_house(self, tag, name):
        room = self.rooms[name] = HouseRoom(self, name, tag, *self.games[tag])
        return room

    def keep_house(self, now, tag):
        """While the house rooms of a game are all racing or full, a newcomer finds another one. It goes when it has been empty for a while."""
        rooms = [r for r in self.rooms.values() if r.house and r.tag == tag]
        spare = [r for r in rooms if r.open]
        if not spare and len(rooms) < self.house_limit and len(self.rooms) < self.max_rooms:
            for number in range(2, self.house_limit + self.max_rooms + 2):
                name = '%s, room %d' % (GAMES[tag].title, number)
                if name not in self.rooms:
                    self.open_house(tag, name).at = number - 1
                    LOG.info('opened "%s"', name)
                    break
        for room in reversed(rooms[1:]):
            if room.players or room.session or len(spare) < 2:
                room.idle = None
            elif room.idle is None:
                room.idle = now
            elif now - room.idle > 30:
                spare.remove(room)
                del self.rooms[room.name]
                LOG.info('closed "%s"', room.name)

    def new_session(self, room):
        # Not to be guessed, and short enough for all versions to write it out in full.
        number = next(n for n in iter(lambda: random.SystemRandom().randrange(100000, 1000000), None) if n not in self.sessions)
        self.sessions[number] = session = Session(self, room, number)
        return session

    def finished(self, room, client, total, best):
        track = room.tracks[(room.at - 1) % len(room.tracks)] if room.house else ''
        self.results.appendleft((time.time(), room.name, room.game.tracks.get(track, ''), client.name, total, best))
        LOG.info('%s finished in %s, best lap %s', client.name, clock(total), clock(best))
        if track and 5 < best < self.best.get(room.tag + '/' + track, (9999,))[0]:
            self.best[room.tag + '/' + track] = (best, client.name)
            self.keep('best_laps.json', self.best)

    async def lobby(self, reader, writer):
        ip = writer.get_extra_info('peername')[0]
        if self.shut_out(ip) or not self.newcomers.pay(ip):
            writer.close()
            return
        if len(self.clients) >= self.max_players or sum(c.ip == ip for c in self.clients) >= 12:
            writer.write(b'SERVER_IS_FULL')
            writer.close()
            return
        try:
            writer.get_extra_info('socket').setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            writer.get_extra_info('socket').setsockopt(socket.SOL_SOCKET, socket.SO_KEEPALIVE, 1)
            for option, value in (('TCP_KEEPIDLE', 20), ('TCP_KEEPINTVL', 5), ('TCP_KEEPCNT', 4)):
                if hasattr(socket, option):
                    writer.get_extra_info('socket').setsockopt(socket.IPPROTO_TCP, getattr(socket, option), value)
        except OSError:
            pass
        client = Client(self, reader, writer)
        self.clients.add(client)
        try:
            await client.run()
        finally:
            self.clients.discard(client)

    def page(self):
        e = html.escape
        out = ['<!doctype html><meta charset=utf-8><meta name=viewport content="width=device-width"><meta http-equiv=refresh content=5>'
               '<title>%s</title><style>body{font:16px system-ui,sans-serif;background:#17100a;color:#f3e6d3;max-width:44rem;margin:2rem auto;'
               'padding:0 1rem}h1{color:#ff9a1e}h2{margin-top:2rem;font-size:1.1rem;color:#ffb75c}table{width:100%%;border-collapse:collapse}'
               'td,th{text-align:left;padding:.35rem .5rem;border-bottom:1px solid #3d2a18}</style><h1>%s</h1>' % (e(self.name), e(self.name))]
        out.append('<p>%d connected, up since %s</p><h2>Rooms</h2><table><tr><th>Room<th>Players<th>Now' %
                   (len(self.clients), time.strftime('%d %b %H:%M', time.localtime(self.since))))
        for room in self.rooms.values():
            now = 'racing' if room.session else 'next: ' + room.game.tracks[room.track] if room.house else 'in the lobby'
            out.append('<tr><td>%s<td>%s<td>%s' % (e(room.name), e(', '.join(p.name for p in room.players)) or '-', e(now)))
        out.append('</table><h2>Best laps</h2><table>')
        for place, (lap, who) in sorted(self.best.items()):
            tag, _, track = place.partition('/')
            if tag in GAMES and track in GAMES[tag].tracks:
                out.append('<tr><td>%s<td>%s<td>%s<td>%s' % (e(GAMES[tag].title), e(GAMES[tag].tracks[track]), clock(lap), e(who)))
        out.append('</table><h2>Last finishes</h2><table>')
        for when, room, track, who, total, lap in self.results:
            out.append('<tr><td>%s<td>%s<td>%s<td>%s<td>best lap %s' % (time.strftime('%H:%M', time.localtime(when)), e(track or room), e(who), clock(total), clock(lap)))
        return ''.join(out) + '</table>'

    async def web(self, reader, writer):
        async def question():
            line = await reader.readline()
            while (await reader.readline()).strip():
                pass
            return line
        self.pages += 1
        try:
            if self.pages > 30:
                return
            line = await asyncio.wait_for(question(), 5)
            good = line.startswith(b'GET / ')
            body = (self.page() if good else 'Not found').encode()
            writer.write(b'HTTP/1.0 %s\r\nContent-Type: text/html; charset=utf-8\r\nContent-Security-Policy: default-src \'none\'; style-src \'unsafe-inline\'\r\nX-Content-Type-Options: nosniff\r\nContent-Length: %d\r\n\r\n' % (b'200 OK' if good else b'404 Not Found', len(body)) + body)
            await writer.drain()
        except (asyncio.TimeoutError, ConnectionError, OSError, ValueError):
            pass
        finally:
            self.pages -= 1
            writer.close()

    async def run(self):
        loop = asyncio.get_event_loop()
        await asyncio.start_server(self.lobby, self.address, self.lobby_port)
        await loop.create_datagram_endpoint(lambda: LobbyDatagrams(self), local_addr=(self.address, self.lobby_port), allow_broadcast=True)
        self.races, _ = await loop.create_datagram_endpoint(lambda: RaceDatagrams(self), local_addr=(self.address, self.race_port))
        if self.page_port:
            await asyncio.start_server(self.web, self.address, self.page_port)
        place = os.environ.get('RUNTIME_DIRECTORY')
        if place:
            await asyncio.start_unix_server(self.orders, os.path.join(place, 'control'))
        LOG.info('%s, version %s: lobby on %d, races on %d, page on %d', self.name, VERSION, self.lobby_port, self.race_port, self.page_port)
        while True:
            await asyncio.sleep(0.25)
            now = time.monotonic()
            for each in list(self.sessions.values()) + [r for r in self.rooms.values() if r.house]:
                try:
                    each.tick(now)
                except Exception:  # one race may go wrong, not all of them
                    LOG.exception('trouble in a race')
                    if isinstance(each, Session):
                        each.end()
            for tag in self.games:
                self.keep_house(now, tag)


def tell_server(words):
    """sudo dirttrack ...: a word to the server that runs on this machine."""
    try:
        with socket.socket(socket.AF_UNIX) as line:
            line.settimeout(10)
            line.connect('/run/dirttrack/control')
            line.sendall((' '.join(words).replace('\n', ' ') + '\n').encode())
            answer = b''
            while True:
                more = line.recv(65536)
                if not more:
                    break
                answer += more
        print(answer.decode().rstrip())
    except PermissionError:
        sys.exit('Run it like this:  sudo dirttrack ' + ' '.join(words))
    except OSError:
        sys.exit('The server is not running. See:  sudo journalctl -u dirttrack -n 20')


def main():
    if sys.argv[1:2] == ['--tell']:
        return tell_server(sys.argv[2:])
    path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), 'server.ini')
    config = configparser.ConfigParser(interpolation=None)
    config['server'] = DEFAULTS
    config.read(path, encoding='utf-8')
    # The system's journal has the time already.
    logging.basicConfig(level=logging.INFO, format='%(message)s' if os.environ.get('JOURNAL_STREAM') else '%(asctime)s %(message)s')
    try:
        asyncio.run(Server(config['server']).run())
    except KeyboardInterrupt:
        pass
    except OSError as error:
        sys.exit('Could not start: %s. Is another copy running?' % error)


if __name__ == '__main__':
    main()
