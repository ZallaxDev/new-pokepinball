"""Kyogre's basin in board pixels. BG2 and BG3 both scroll at camera X + 8."""

import build_model as bm
import legendary
import machine

PALETTE = ((8, 24, 76), (12, 72, 179), (38, 207, 255))


def prepare(data):
    data['ramp_full'] = [pixel for row in legendary.layer('kyogre', 3) for pixel in row]


def backglass(atlas, cabinet, background):
    machine.bonus_backglass(atlas, background is not None, 'kyogre')
    legendary.pack_texture(cabinet, 'kyogre_shore.png')


def build(model, materials):
    bm.MATERIALS[:] = materials
    legendary.basin(model, 'kyogre', PALETTE, legendary.layer('kyogre', 2))
    colours = [(16, 73, 137), (28, 148, 220), (99, 219, 255), (223, 255, 255), (52, 181, 246), (13, 100, 193)]
    legendary.crystals(model, 'kyogre', colours)
    machine.build(model, bm.Builder, short=True, length=280, palette=PALETTE)
    return list(model.objects)
