"""
Offers the extensions that ZeroSpades knows, says what a client answers, and lets more than 32
players in. A player called "Extensions" gets one of everything after joining, some of it wrong as
from a careless server, and is thrown out in the end.
"""
import os
import struct

import enet
import pyspades.player
from twisted.internet import reactor

pyspades.player.min = lambda a, b: b  # its own limit is min(32, max_players)


def apply_script(protocol, connection, config):
    class ExtProtocol(protocol):
        def __init__(self, *arg, **kw):
            protocol.__init__(self, *arg, **kw)
            self.available_proto_extensions = [
                (i, 1) for i in (0, 32, 48, 0x31, 0x32, 0x33, 192, 193, 194)]
            first = int(os.environ.get('FIRST_ID', 0))  # to reach the high numbers with few players
            for _ in range(first):
                self.player_ids.pop()

    class ExtConnection(connection):
        def on_login(self, name):
            print('EXTINFO', self.player_id, name, self.client_string,
                  sorted(self.proto_extensions.items()), flush=True)
            if name == 'Extensions' or os.environ.pop('EXT_ALL', None):  # only the first one
                reactor.callLater(1.5, self.show_everything)
            return connection.on_login(self, name)

        def loader_received(self, loader):
            data = bytes(loader.data)
            if data[:1] == b'\x3c':  # what the client can do, which comes before the map
                connection.loader_received(self, loader)
                self.greet()
                return
            if data[:1] == b'\x70':  # Teamplay
                print('TEAMPLAY', self.player_id, data.hex(), flush=True)
                if len(data) >= 24 and data[1] == 1:  # everybody sees it for a while
                    shown = (data[:2] + bytes([self.player_id]) + data[3:15] +
                             struct.pack('<fBBBBB', 8, 0, 90, 255, 90, 0) + data[24:])
                    for p in self.protocol.players.values():
                        if 48 in p.proto_extensions:
                            p.raw(shown)
                return
            if data[:1] != b'\x72' or self.player_id is None:  # Flashlight
                return connection.loader_received(self, loader)
            print('FLASHLIGHT', self.player_id, data.hex(), flush=True)
            if len(data) == 4 and data[1] == 0 and data[2] == self.player_id and self.hp:
                for p in self.protocol.players.values():
                    if 0x32 in p.proto_extensions:
                        p.raw(data)
                # the second time that Somebody's light goes on, they get a new life
                if data[3] and self.name == 'Somebody':
                    self.lights_on = getattr(self, 'lights_on', 0) + 1
                    if self.lights_on == 2:
                        reactor.callLater(0.5, self.spawn)

        def raw(self, data):
            self.peer.send(0, enet.Packet(data, enet.PACKET_FLAG_RELIABLE))

        def on_chat(self, value, global_message):
            print('CHAT', self.player_id, 'all' if global_message else 'team', ascii(value),
                  flush=True)
            return connection.on_chat(self, value, global_message)

        def greet(self):
            """All of this may come while the map is still on its way."""
            extensions = self.proto_extensions
            print('GREET', sorted(extensions.items()), flush=True)
            if 0x33 in extensions:
                for wrong in (b'\x73', b'\x73\0\0\0', b'\x73\5\1\0\0\0\0\0'):
                    self.raw(wrong)
                self.raw(struct.pack('<BBHHBB', 0x73, 0, 0, 0, 0, 0))  # night
            if 48 in extensions:
                self.raw(struct.pack('<BBBff', 0x70, 0, 7, 0, -1))
            if 0x32 in extensions:
                self.raw(struct.pack('<9B', 114, 2, 255, 60, 128, 255, 255, 255, 0))
                self.raw(struct.pack('<9B', 114, 2, 31, 11, 128, 255, 255, 255, 0))  # kept?

        def show_team(self, other):
            """Marks and pings, and what no client should fall for."""
            forever, nothing = float('inf'), float('nan')
            place = self.world_object.position

            def ping(player, x, y, z, seconds, surfaces, text=b''):
                self.raw(struct.pack('<BBBffffBBBBB', 0x70, 1, player, x, y, z, seconds, surfaces,
                                     40, 200, 255, 0) + text)

            def mark(player, seconds, surfaces, flags, text=b''):
                self.raw(struct.pack('<BBBfBBBBBB', 0x70, 2, player, seconds, surfaces, flags,
                                     40, 40, 255, 0) + text)
            ping(other, place.x, place.y + 9, place.z, 20, 0, b'Here\r\n')
            ping(255, 10, 20, 30, forever, 7, 'Gr\u00fc\u00dfe'.encode() + b'\xff')
            mark(other, forever, 7, 3, b'The leader')
            mark(self.player_id, 20, 0, 0)
            ping(9, nothing, 20, 30, 20, 0)
            ping(10, 600, 20, 30, 20, 0)
            ping(11, 1, 2, 3, -1, 0)
            ping(12, 1, 2, 3, 0, 0)
            mark(13, nothing, 0, 0)
            mark(200, 0, 0, 0)
            for wrong in ('', '00', '0007', '01', '02', '0200000000', '09', '01' * 23):
                self.raw(b'\x70' + bytes.fromhex(wrong))

        def send_menus(self):
            slices = [(0, 'Aimed at %p, %b, %h, %r, 100 %%', 'Tell the server', 'Whom, and where')]
            slices += [(1, 'Hello', '', ''), (0, '', '', ''), (0, '/pingmark %h', 'Look there', ''),
                       (0, '/pm %p Hi', '\xffGr\u00fc\u00dfe', ''), (0, '', '\n', 'Nothing')]
            pie = b'\xff\0A server\0' + b''.join(
                struct.pack('<BB', 0, flags) + b'\0'.join(
                    b'\xff' + t[1:].encode() if t[:1] == '\xff' else t.encode('cp437')
                    for t in texts) + b'\0' for flags, *texts in slices)
            good = b'\x71\0\2' + pie + pie
            self.raw(good)
            for wrong in (b'\x71', b'\x71\0', b'\x71\7' + good[2:], good[:-1], good + b'\0',
                          b'\x71\0\xff' + pie, good.replace(b'Hello', b'\xff\xc3'),
                          good.replace(b'Hello', b'Hello' * 20000)):
                self.raw(wrong)
            reactor.callLater(1, lambda: self.raw(b'\x71\0\0'))  # no menu at all

        def show_everything(self):
            other = next((p.player_id for p in self.protocol.players.values() if p is not self), 0)
            self.show_team(other)
            reactor.callLater(1.5, lambda: self.raw(b'\x73\0\1\0\0\0\0\0'))  # day
            self.send_chat_status('A big message')
            self.send_chat_notice('A notice')
            for amount in (17, 17, 17):  # one shot with three pellets
                self.raw(struct.pack('<BBB', 96, other, amount))
            self.raw(struct.pack('<BBh', 96, other, -30))
            self.raw(struct.pack('<BBi', 96, other, 120))
            self.raw(struct.pack('<BB', 96, other))  # too short
            self.raw(struct.pack('<BBB', 96, 250, 5))  # nobody
            self.raw(struct.pack('<9B', 114, 2, 255, 60, 128, 255, 255, 255, 0))  # all are white
            self.raw(struct.pack('<9B', 114, 2, other, 60, 128, 80, 120, 255, 0))  # but this one
            self.raw(struct.pack('<4B', 114, 0, other, 1))
            for wrong in ('', '00', '00fa', '00fa01', '0001', '02', '02ff3c', '09010203'):
                self.raw(b'\x72' + bytes.fromhex(wrong))
            self.send_menus()
            self.raw(struct.pack('<BBB', 29, self.player_id, self.team.id))  # Change Team
            self.raw(struct.pack('<BBB', 29, other, 255))  # as a client asks to watch
            self.raw(struct.pack('<BBB', 29, 250, 1))  # nobody
            self.raw(struct.pack('<BBB', 30, self.player_id, 77))  # Change Weapon
            self.raw(struct.pack('<Bfff', 1, 0, 0, 0))  # Orientation Data
            self.raw(struct.pack('<Bfff', 1, 0, 3, 0))
            self.raw(struct.pack('<BBiiiiii', 14, other, -3, 5, 20, 4, 5, 20))  # Block Line
            self.raw(struct.pack('<BBBiii', 13, other, 0, 600, 5, 20))  # Block Action
            reactor.callLater(1, lambda: self.send_chat_warning('A warning'))
            reactor.callLater(2, lambda: self.send_chat_error('An error'))
            reactor.callLater(3, lambda: self.disconnect(10, 'Too many kittens'))

    return ExtProtocol, ExtConnection
