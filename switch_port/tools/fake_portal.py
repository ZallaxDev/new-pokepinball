# A stand-in for the desktop portal's FileChooser (org.freedesktop.portal), for
# scripts/check_pick.sh on a private session bus. OpenFile is answered after
# 0.3 s with PORTAL_RESPONSE: 0 PORTAL_URI chosen, 1 closed, 2 ended in another
# way, 9 no answer (the game closes the Request). What it was asked is written
# in PORTAL_LOG. Needs PyGObject.
import os
from gi.repository import Gio, GLib
XML = """<node><interface name='org.freedesktop.portal.FileChooser'>
<method name='OpenFile'><arg type='s' direction='in'/><arg type='s' direction='in'/>
<arg type='a{sv}' direction='in'/><arg type='o' direction='out'/></method></interface>
<interface name='org.freedesktop.portal.Request'><method name='Close'/></interface></node>"""
node = Gio.DBusNodeInfo.new_for_xml(XML)
log = open(os.environ['PORTAL_LOG'], 'a')
def call(conn, sender, path, iface, method, params, inv):
    if method == 'Close':
        log.write('closed %s\n' % path); log.flush(); inv.return_value(None); return
    parent, title, opts = params.unpack()
    log.write('OpenFile parent=%r title=%r opts=%r\n' % (parent, title, opts)); log.flush()
    handle = '/org/freedesktop/portal/desktop/request/%s/%s' % (sender[1:].replace('.', '_'), opts['handle_token'])
    inv.return_value(GLib.Variant('(o)', (handle,)))
    response = int(os.environ.get('PORTAL_RESPONSE', '0'))
    if response == 9:  # never answers (closed by the game)
        conn.register_object(handle, node.interfaces[1], call, None, None); return
    def send():
        res = {'uris': GLib.Variant('as', [os.environ['PORTAL_URI']])} if response == 0 else {}
        conn.emit_signal(None, handle, 'org.freedesktop.portal.Request', 'Response', GLib.Variant('(ua{sv})', (response, res)))
        return False
    GLib.timeout_add(300, send)
def acquired(conn, name):
    conn.register_object('/org/freedesktop/portal/desktop', node.interfaces[0], call, None, None)
Gio.bus_own_name(Gio.BusType.SESSION, 'org.freedesktop.portal.Desktop', 0, acquired, None, None)
GLib.MainLoop().run()
