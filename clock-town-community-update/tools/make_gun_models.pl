#!/usr/bin/perl
# Makes the guns: an AK-47, a six-shot grenade launcher and a pump-action shotgun, all with a short stock, because Link is
# small and they are drawn big (see GUN_SIZE in gun_pose.c).
# The grip is at the origin, where the right hand holds it, and the muzzle points to +Z.
# Usage: make_gun_models.pl <output .c> [<preview .png>]
use strict; use warnings; use File::Basename; use File::Spec; require(File::Spec->rel2abs(dirname(__FILE__)) . "/model_kit.pl");
our (%X, %M, %P, $part);
srand(47);
# Wood with a grain along the barrel, and worn metal
sub tone { my ($w, $h, $f) = @_; my @p; for my $y (0 .. $h - 1) { for my $x (0 .. $w - 1) { my $v = $f->($x, $y); $v = 0 if $v < 0; $v = 255 if $v > 255; push @p, int $v } } [$w, $h, \@p] }
my @row = map { 205 + rand(50) - ($_ % 5 == 0 ? 45 : 0) } 0 .. 31;
$X{wood} = tone(32, 32, sub { my ($x, $y) = @_; $row[($y + int(1.6 * sin($x * .3926))) & 31] + rand(12) });
$X{metal} = tone(16, 16, sub { 215 + rand(40) });
$X{env} = tone(16, 16, sub { my ($x, $y) = @_; my $k = 1 - $y / 15; $k > .55 ? 150 + 100 * $k : $k > .45 ? 30 : 60 * $k + 20 });
$M{wood} = [[150, 76, 32], 0, 'wood', 60]; $M{steel2} = [[58, 60, 66], 0, 'metal', 20]; $M{poly} = [[40, 40, 44], 0, 'metal', 20];
$M{chrome} = [[88, 90, 98], 150]; $M{redshell} = [[205, 28, 24], 60]; $M{brass} = [[205, 156, 60], 150]; $M{bore} = [[8, 8, 10], 0, 'metal', 20];
sub cyl { my ($m, $r, $n, $x, $y, $z0, $z1) = @_; lathe($m, $n, 40, {}, [$x, $y, $z0], [0, 0, 1], [0, $r], [$z1 - $z0, $r]) }

# AK-47
$M{magblack} = [[24, 24, 28], 45]; $M{magrib} = [[50, 51, 57], 60]; $M{edge} = [[84, 86, 94], 0, 'metal', 20];
# The AK has a heavy barrel, vents and a big muzzle brake: a bit stylized, chosen from five.
# A curved magazine: half width, then for each step [z, y, depth]. With a raised panel on the sides and a floor plate.
sub mag { my ($w, @s) = @_; my $y0 = $s[0][1]; my $h = $y0 - $s[-1][1];
  my $r = sub { my ($q, $w, $f) = @_; my ($z, $y, $d) = @$q; $d *= $f; my $k = ($y0 - $y) / $h * .62; my ($c, $s) = (cos $k, sin $k); [[-$w, $y - $s * $d / 2, $z - $c * $d / 2], [$w, $y - $s * $d / 2, $z - $c * $d / 2], [$w, $y + $s * $d / 2, $z + $c * $d / 2], [-$w, $y + $s * $d / 2, $z + $c * $d / 2]] };
  loft('magblack', 25, {}, map { $r->($_, $w, 1) } @s); loft('magrib', 25, {}, map { $r->($_, $w + 1, .34) } @s[1 .. $#s - 1]);
  my ($a, $b) = @s[-2, -1]; my @e = map { $b->[$_] + ($b->[$_] - $a->[$_]) * .28 } 0, 1; loft('magrib', 25, {}, $r->($b, $w + 1, 1.12), $r->([@e, $b->[2]], $w + 1, 1.12)); }
$M{wood} = [[112, 50, 22], 0, 'wood', 60];
$part = 'ak_body';
# The right side is like that of a real one: a cut in the side, filled by the bolt carrier with the handle at its very
# front, a narrow slot behind it for the handle, the long safety lever below that, and ribs over the dust cover.
$M{carrier} = [[92, 94, 101], 60]; $M{dull} = [[70, 72, 79], 0, 'metal', 20];
box('steel2', -7, 7, 5, 16.6, -17, 46, {}, 1.2); box('steel2', -7, 7, 14, 22, 25, 46, {}, 1.2); box('bore', -3, 6.4, 15, 24.6, -16.4, 26, {}, .3); box('steel2', 5, 7, 14, 22, -17, 26, {}, .6);
sub cover { my ($z, $y, $w) = @_; $w ||= 0; [map { [$_->[0] * (1 + $w / 7), $_->[1] + ($_->[1] > 25 ? $w : 0), $z] } [7, 17], [7, 25.5], [5.4, 28.8], [2.6, 30], [-2.6, 30], [-5.4, 28.8], [-7, 25.5], [-7, $y], [-2.4, $y], [-2.4, 17]] }
loft('steel2', 40, {}, cover(-17, 16), cover(-13.5, 16)); loft('steel2', 40, {}, cover(-13.5, 18.9), cover(2.6, 18.9)); loft('steel2', 40, {}, cover(2.6, 23.4), cover(25.5, 23.4));
for my $z (-11, -4, 3.4, 10.5, 17.6) { my $y = $z < 3 ? 21 : 24.6; loft('dull', 40, {}, cover($z, $y, .1), cover($z + .7, $y, .9), cover($z + 2.3, $y, .9), cover($z + 3, $y, .1)) }
box('dull', -2.4, 2.4, 22, 26, -19.4, -16.6, {}, .6);
plate('dull', -6.8, -8.1, .4, {}, [-15.2, 15.6], [-13, 16.6], [-10, 16], [6, 13.4], [17, 13.2], [17, 10.4], [5, 10.4], [-11, 11.4], [-14.6, 12.4]); box('dull', -10.4, -7.8, 10.6, 12.4, 12.6, 16.6, {}, .4);
lathe('edge', 10, 40, {}, [-7.8, 14, -12.6], [-1, 0, 0], [0, 2], [.9, 1.8]);
for my $p ([30, 9], [30, 17], [40, 9], [40, 17]) { lathe('edge', 8, 40, {}, [-6.8, $p->[1], $p->[0]], [-1, 0, 0], [0, 1.3], [.8, .8]) }
box('steel2', -6, 6, 20, 33, 25, 44, {}, 1.5); box('edge', -4, 4, 32, 37, 28, 36, {}, 1);
plate('wood', -6, 6, 1.8, {}, [-15, 20], [-24, 19], [-49, 16], [-49, -14], [-42, -14], [-34, -2], [-24, 3], [-15, 6]);
box('steel2', -6, 6, -14, 16, -53, -48, {}, 1.5);
plate('wood', -5, 5, 1.6, {}, [-11, 7], [0, 7], [-2, -21], [-14, -20]);
box('steel2', -1.5, 1.5, -6, -3, -2, 15, {}, .5); box('steel2', -1.5, 1.5, -5, 7, 13, 15, {}, .4); box('edge', -1, 1, -2, 7, 5, 7, {}, .4);
loft('wood', 50, {}, sec(46, 9, 1, 20, 3.4, 10), sec(76, 9, 1, 20, 3.4, 10), sec(82, 8, 3, 19, 3, 10));
box('steel2', -7, 7, 20, 31, 45, 82, {}, 2); for my $z (50, 58, 66, 74) { box('bore', -7.6, 7.6, 23, 28, $z, $z + 4, {}, .5) } # Vented heat shield
cyl('steel2', 6, 12, 0, 14, 80, 122); for my $z (102, 107, 112) { cyl('edge', 7.4, 12, 0, 14, $z, $z + 2) } # Heavy barrel with cooling rings
cyl('steel2', 3.6, 8, 0, 26, 80, 94); box('steel2', -6, 6, 6, 31, 88, 98, {}, 2); box('edge', -2, 2, 19, 36, 90, 95, {}, .8);
box('steel2', -8, 8, 6, 22, 118, 142, {}, 3); for my $z (122, 129, 136) { box('bore', -8.6, 8.6, 10, 18, $z, $z + 3.4, {}, .5) } # A big muzzle brake
cyl('bore', 4.4, 10, 0, 14, 141, 142.8);
$part = 'ak_mag'; mag(5, [27, 7, 17], [28.5, -8, 17.5], [33, -24, 18], [41, -39, 18], [49, -49, 17.5]);
$part = 'ak_bolt'; loft('carrier', 40, {}, map { my $z = $_; [map { my $a = 3.14159 * $_ / 6; [-3.2 - 3.2 * sin $a, 19.9 + 3 * cos $a, $z] } 0 .. 6] } 4, 24.6);
box('bore', -6.7, -4, 17, 19, 8, 17, {}, .2); tube('carrier', [2.8, 2.3, 2.3, 2.6, 1.9], 8, {}, [-5, 20.4, 21.4], [-9.5, 20.6, 22], [-13.5, 21.2, 21.6], [-17, 22.2, 19.8], [-19, 23, 17.6]);

# Grenade launcher with a big drum
$M{olive} = [[86, 96, 56], 0, 'metal', 60]; $M{shine} = [[196, 150, 52], 90];
$M{gunblack} = [[27, 27, 31], 45];
$part = 'launcher_body';
box('steel2', -8, 8, -3, 34, -18, 11, {}, 4); box('steel2', -5.5, 5.5, 29, 36, -12, 54, {}, 2); box('steel2', -5, 5, -8, -3, 6, 54, {}, 1.5); box('steel2', -8, 8, -7, 35, 48, 57, {}, 3.5); box('edge', -9, 9, 2, 5, -15, 8, {}, .8);
cyl('steel2', 10.4, 14, 0, 21, 55, 108); cyl('edge', 12, 14, 0, 21, 57, 63); lathe('steel2', 14, 40, {}, [0, 21, 94], [0, 0, 1], [0, 10.6], [3, 13], [15, 13], [18, 12]); cyl('bore', 9, 14, 0, 21, 111, 112.8);
plate('poly', -5.4, 5.4, 1.8, {}, [-11, 6], [2, 6], [-1, -22], [-14, -21]);
tube('steel2', 1.5, 6, {}, [0, -12, -3], [0, -14, 2], [0, -13, 9], [0, -9, 13], [0, -4, 14]); # Trigger guard
tube('edge', 1.3, 6, {}, [0, -2, 5], [0, -6, 5], [0, -10, 7]);
plate('poly', -5.4, 5.4, 1.8, {}, [61, 11], [76, 11], [75, -16], [63, -16]); box('steel2', -6, 6, 7, 13, 58, 79, {}, 1.5);
box('steel2', -2.4, 2.4, 9, 14, -46, -16, {}, 1); box('poly', -4.4, 4.4, -10, 17, -53, -46, {}, 2);
box('steel2', -3, 3, 35, 45, 4, 12, {}, 1.2); box('brass', -1.4, 1.4, 33, 42, 100, 105, {}, .5);
# Six fat tubes around the middle, like a giant revolver: you can see the grenades in them
$part = 'launcher_drum'; cyl('steel2', 9, 12, 0, 0, 14, 46);
for my $i (0 .. 5) { my $a = $i * 1.0472; my ($x, $y) = (10.4 * sin $a, 10.4 * cos $a); cyl('gunblack', 6.6, 10, $x, $y, 14, 46); cyl('bore', 5, 10, $x, $y, 45.5, 46.6); cyl('shine', 5, 10, $x, $y, 12, 14.6); lathe('brass', 10, 40, {}, [$x, $y, 44], [0, 0, 1], [0, 4.4], [4, 3.6], [6, 1.6]) }
$part = 'grenade'; cyl('shine', 4.4, 12, 0, 0, -9, -2); loft('olive', 40, {}, map { my ($z, $k) = @$_; [map { [$k * cos($_ * .5236), $k * sin($_ * .5236), $z] } 0 .. 11] } [-2, 4.2], [4, 4.2], [8, 3.2], [10.5, 1.2]);

# The one that flies around, short and fat, and bright enough to see from far away
$M{green} = [[120, 158, 52], 0, 'metal', 60];
$part = 'grenade_big'; cyl('shine', 6.4, 14, 0, 0, -11, -5); cyl('glow', 6.7, 14, 0, 0, -5, -1.5);
loft('green', 40, {}, map { my ($z, $k) = @$_; [map { [$k * cos($_ * .5236), $k * sin($_ * .5236), $z] } 0 .. 11] } [-1.5, 6.4], [5, 6.4], [9, 4.6], [11, 1.8]);

# Pump-action shotgun
$M{sgwood} = [[150, 72, 28], 0, 'wood', 60];
$part = 'shotgun_body';
box('steel2', -7, 7, 1, 27, -15, 44, {}, 4); box('edge', -8, 8, 4, 6, -12, 40, {}, .8); box('chrome', -8, -6.4, 13, 21, 8, 27, {}, .5);
plate('sgwood', -6, 6, 1.8, {}, [-13, 22], [-22, 16], [-49, 13], [-49, -16], [-42, -16], [-27, -5], [-19, -14], [-12, -10], [-9, 4]);
box('steel2', -6, 6, -17, 14, -54, -48, {}, 1.8);
tube('steel2', 1.5, 6, {}, [0, 3, -5], [0, -4, -4], [0, -7, -1], [0, -7, 7], [0, -4, 11], [0, 3, 13]); # Trigger guard: a small loop, closed at both ends
tube('edge', 1.3, 6, {}, [0, 3, 3], [0, -1, 3], [0, -4, 5]);
cyl('steel2', 5.4, 12, 0, 21, 42, 146); cyl('steel2', 4.6, 10, 0, 10, 42, 128); cyl('edge', 5.6, 10, 0, 10, 124, 131); box('steel2', -5, 5, 8, 24, 114, 121, {}, 1.5);
cyl('edge', 6.6, 12, 0, 21, 140, 148); cyl('bore', 4, 10, 0, 21, 147, 148.8); box('brass', -1.4, 1.4, 26, 31, 140, 144, {}, .5);
$part = 'shotgun_pump'; loft('sgwood', 60, {}, sec(54, 7, 2, 18, 2.6, 10), sec(58, 9, 0, 18, 2.6, 10), sec(84, 9, 0, 18, 2.6, 10), sec(89, 7, 2, 18, 2.6, 10));
for my $z (61, 67, 73, 79) { box('bore', -9.6, 9.6, 3, 14, $z, $z + 2, {}, .4) }
$part = 'casing'; cyl('brass', 2.2, 8, 0, 0, -5, 5); cyl('bore', 1.4, 6, 0, 0, 4.6, 5.2);
$part = 'gunshell'; cyl('redshell', 2.4, 8, 0, 0, -4, 6); cyl('brass', 2.7, 8, 0, 0, -8, -4);

# A grip along a curved line: for each step [z, y, how far to the front, how far to the back, half width]
sub grip { my ($m, $e, $n, @s) = @_; my @p; for my $i (0 .. $#s - 1) { my ($a, $b, $c, $d) = @s[$i ? $i - 1 : 0, $i, $i + 1, $i + 2 > $#s ? $#s : $i + 2];
    for my $k (0 .. $n - 1) { my $t = $k / $n; push @p, [map { .5 * (2 * $b->[$_] + ($c->[$_] - $a->[$_]) * $t + (2 * $a->[$_] - 5 * $b->[$_] + 4 * $c->[$_] - $d->[$_]) * $t * $t + (3 * $b->[$_] - $a->[$_] - 3 * $c->[$_] + $d->[$_]) * $t ** 3) } 0 .. 4] } } push @p, $s[-1];
  loft($m, 48, {}, map { my $i = $_; my ($z, $y, $f, $b, $w) = @{ $p[$i] }; my ($u, $v) = @p[$i ? $i - 1 : 0, $i < $#p ? $i + 1 : $i]; my ($dz, $dy) = ($v->[0] - $u->[0], $v->[1] - $u->[1]); my $l = sqrt($dz * $dz + $dy * $dy); ($dz, $dy) = ($dz / $l, $dy / $l);
    [map { my $a = 6.2831853 * ($_ + .5) / 16; my ($s, $c) = (sin $a, cos $a); my $q = ($s <=> 0) * abs($s) ** (2 / $e); $q *= $s > 0 ? $f : $b; [$w * ($c <=> 0) * abs($c) ** (2 / $e), $y + $q * $dz, $z - $q * $dy] } 0 .. 15] } 0 .. $#p) }
sub stud { my ($m, $x, $y, $z, $r) = @_; for my $s (-1, 1) { lathe($m, 10, 40, {}, [$x * $s, $y, $z], [$s, 0, 0], [0, $r], [1, $r * .8]) } }

# The big .50 revolver: stainless steel, a barrel with a full lug below it and ports near the muzzle, and a rubber grip
$M{inox} = [[118, 120, 127], 90]; $M{inoxdark} = [[84, 86, 92], 80]; $M{rubber} = [[27, 27, 30], 0, 'metal', 20]; $M{sight} = [[214, 34, 26], 30];
$part = 'revolver_body';
# Black rubber with finger grooves
$M{rubber} = [[44, 44, 49], 0, 'metal', 20];
grip('rubber', 2.5, 2, [-5, 9.4, 8.8, 8.6, 9.6], [-8.6, 3.4, 9.6, 9.6, 10.4], [-11.4, -3, 8.8, 8.8, 8.8], [-13.4, -10, 8.4, 8.4, 8.2], [-15.4, -17, 8.4, 8.4, 8.2], [-17, -22, 8.8, 8.8, 9], [-18.6, -26.4, 12, 10.6, 11.4], [-20.2, -30, 10.4, 11, 12], [-22, -34, 13.4, 12, 12.6], [-23.6, -38.4, 13.4, 12, 12], [-24.2, -40.6, 11, 10, 10]);
stud('inox', 10.2, 2.6, -7.8, 2.6);
plate('inox', -7.6, 7.6, 2, {}, [5, 5], [5, 39], [-8, 38], [-11.4, 31], [-11.8, 24], [-13.2, 18], [-16, 13], [-19, 8.6], [-20.4, 4], [-19.6, -1], [-14, -6], [-6, -5], [2, 1]); # Behind the cylinder, and down into the grip
box('inox', -6, 6, 35, 41.5, 1, 49, {}, 1.8); box('inox', -7.4, 7.4, 0, 7.5, 0, 49, {}, 2); box('inox', -7.8, 7.8, 1, 41, 37.8, 50, {}, 2.2);
lathe('inoxdark', 10, 40, {}, [7.4, 21, -2], [1, 0, 0], [0, 3], [1.2, 2.6]); box('inoxdark', 7, 9.6, 15, 20, -9, -3, {}, .6); # The catch on the left
tube('inox', 2.7, 8, {}, [0, 4, 29], [0, -5, 29], [0, -12, 25], [0, -15.5, 17], [0, -15.5, 8], [0, -13, 1], [0, -10, -8]); tube('inoxdark', [2.6, 2.3, 1.7], 6, {}, [0, 4, 13], [0, -3, 15.4], [0, -9.5, 14]);
cyl('inox', 9.6, 14, 0, 29.4, 48, 116); cyl('inoxdark', 10.6, 14, 0, 29.4, 110, 124); loft('inox', 45, {}, sec(48, 7, 5, 27, 4, 12), sec(84, 7, 5, 27, 4, 12), sec(94, 6.6, 13, 27, 4, 12), sec(112, 6, 17, 27, 4, 12)); # Barrel and lug
box('bore', -7.5, 7.5, 10, 14.6, 54, 81, {}, .5); # The rod in its slot
box('inox', -3.4, 3.4, 36, 41.5, 48, 122, {}, 1.2); for my $z (88, 95, 102) { box('bore', -9.4, 9.4, 30.6, 35, $z, $z + 4, {}, .6) }
plate('steel2', -2.4, 2.4, .6, {}, [96, 41], [121, 41], [121, 48], [116, 49]); plate('sight', -2.8, 2.8, .5, {}, [106, 44.6], [118, 48.2], [118.5, 50.4], [114, 50.4]);
box('steel2', -5, 5, 40, 43.6, -9, 5, {}, .8); box('steel2', -5, -1.6, 42, 47, -9, -5, {}, .4); box('steel2', 1.6, 5, 42, 47, -9, -5, {}, .4);
cyl('bore', 6, 12, 0, 29.4, 123.4, 124.8);
# Around its own axis, with five chambers
$part = 'revolver_cylinder';
{ my $ring = sub { my ($z, $r, $cut) = @_; [map { my $a = 6.2831853 * $_ / 30; my $f = cos(5 * $a + 3.14159); my $q = $r - ($f > .1 ? $cut * ($f - .1) : 0); [$q * sin $a, $q * cos $a, $z] } reverse 0 .. 29] };
  loft('inox', 30, {}, $ring->(5.6, 14.2, 0), $ring->(6.6, 15, 0), $ring->(16, 15, 0), $ring->(20, 15, 3), $ring->(35.6, 15, 3.3), $ring->(36.8, 14.2, 3)); }
for my $i (0 .. 4) { my $a = $i * 1.2566371; my ($x, $y) = (8.4 * sin $a, 8.4 * cos $a); cyl('bore', 3.7, 10, $x, $y, 36.2, 37.3); cyl('brass', 4.2, 10, $x, $y, 4.8, 6); cyl('inoxdark', 1.3, 6, $x, $y, 4.4, 5.2) }
cyl('inoxdark', 3, 8, 0, 0, 4.2, 38);
$part = 'revolver_hammer'; plate('inoxdark', -3, 3, .8, {}, [-2, -4], [4, -4], [4, 7], [0, 9], [-9, 13], [-10, 11], [-4, 6]);
# Five big rounds in a loader, and one fired case
$part = 'revolver_rounds'; for my $i (0 .. 4) { my $a = $i * 1.2566371; my ($x, $y) = (8.4 * sin $a, 8.4 * cos $a); cyl('brass', 3.6, 10, $x, $y, -14, 6); lathe('steel2', 10, 40, {}, [$x, $y, 6], [0, 0, 1], [0, 3.4], [5, 3], [8, 1.8]) } cyl('gunblack', 11, 14, 0, 0, -20, -13); cyl('edge', 4, 8, 0, 0, -28, -20);
$part = 'bigcase'; cyl('brass', 2.6, 10, 0, 0, -7, 6); cyl('brass', 3, 10, 0, 0, -8, -6.6); cyl('bore', 2, 8, 0, 0, 5.8, 6.3);

# The flamethrower, after the one from the Second World War: a long thin gun with two grips and a fat igniter at the front, and
# the tanks that Link carries on his back
$M{army} = [[92, 100, 58], 0, 'metal', 60]; $M{armydark} = [[60, 66, 40], 0, 'metal', 60]; $M{hazard} = [[222, 176, 40], 0, 'metal', 40];
$part = 'flamer_body';
plate('poly', -7.6, 7.6, 2.6, {}, [-15, 8], [3, 8], [0, -27], [-19, -26]); for my $y (-21, -15, -9, -3) { box('steel2', -8.2, 8.2, $y, $y + 2.4, -13.5 + $y * .1, -3.5 + $y * .1, {}, .7) } box('steel2', -8.4, 8.4, 5, 27, -22, 22, {}, 3.2); box('armydark', -9.4, 9.4, 10, 22, -15, 14, {}, 1.6);
tube('steel2', 2.4, 8, {}, [0, 8, 21], [0, -4, 21], [0, -10.5, 17], [0, -12.5, 9], [0, -12.5, 1], [0, -11, -8]); tube('edge', [2.2, 2, 1.5], 6, {}, [0, 7, 9], [0, 0, 10.4], [0, -6, 9]);
cyl('steel2', 5.6, 12, 0, 19, 18, 122); cyl('army', 3.4, 8, 0, 8.4, 18, 118); for my $z (30, 58, 88) { box('steel2', -6.6, 6.6, 4, 26, $z, $z + 5, {}, 1.6) }
plate('poly', -7.2, 7.2, 2.6, {}, [53, 6], [72, 6], [70, -26], [54, -26]); box('steel2', -7.8, 7.8, 1, 7, 51, 74, {}, 1.6);
lathe('army', 14, 40, {}, [0, 16, 112], [0, 0, 1], [0, 7], [4, 13.4], [28, 13.4], [31, 11]); for my $i (0 .. 7) { my $a = ($i + .5) * .7854; for my $z (120, 129) { lathe('bore', 7, 40, {}, [12.8 * sin $a, 16 + 12.8 * cos $a, $z], [sin $a, cos $a, 0], [0, 2.4], [.9, 2.3]) } }
cyl('steel2', 8.4, 12, 0, 16, 142, 154); cyl('bore', 6.4, 12, 0, 16, 153.4, 154.8); 
# The pilot light: a thin pipe from the gas line, below the igniter, with a small burner that points into the stream
tube('brass', 1.7, 8, {}, [0, 7, 96], [0, 3, 101], [0, .4, 107], [0, .4, 143], [0, 1.6, 149], [0, 3.4, 153]); lathe('brass', 10, 40, {}, [0, 2.6, 151.4], [0, .42, .91], [0, 1.8], [1, 2.9], [5, 2.9], [5.1, 2]); lathe('bore', 10, 40, {}, [0, 4.6, 155.8], [0, .42, .91], [0, 2.1], [.2, 2.1]);
for my $z (116, 136) { box('steel2', -2.8, 2.8, -2.2, 5, $z, $z + 3, {}, .8) }
tube('steel2', [6, 6, 5.4, 5.4], 10, {}, [0, 16, -18], [0, 16, -26], [0, 12, -32], [0, 4, -34]); box('hazard', -9.9, 9.9, 13.4, 18.6, -11, 10, {}, .5);
# A piece of the hose, one unit long
$part = 'flamer_hose'; cyl('gunblack', 5, 8, 0, 0, 0, 10);
# +Y is up along his back, +Z away from it, and the origin is between his shoulders
$part = 'flamer_tanks';
for my $s (-1, 1) { my $x = 17.5 * $s; lathe('army', 14, 50, {}, [$x, -62, 18], [0, 1, 0], [0, 5], [3, 12], [9, 16], [84, 16], [90, 12], [93, 5]); for my $y (-46, 14) { lathe('armydark', 14, 40, {}, [$x, $y, 18], [0, 1, 0], [0, 16.7], [4, 16.7]) } lathe('brass', 8, 40, {}, [$x, 31, 18], [0, 1, 0], [0, 3.4], [7, 3.4]);
  box('steel2', $x - 2.6, $x + 2.6, -50, 24, -3, 3, {}, 1) }
lathe('hazard', 12, 50, {}, [0, -40, 34], [0, 1, 0], [0, 3], [3, 8.4], [56, 8.4], [60, 3]); tube('steel2', 1.8, 6, {}, [-17.5, 36, 18], [0, 40, 22], [17.5, 36, 18]); tube('steel2', 1.6, 6, {}, [0, 20, 34], [0, 34, 30], [0, 40, 22]);
box('steel2', -22, 22, -30, -26, -3, 6, {}, 1); box('steel2', -22, 22, 6, 10, -3, 6, {}, 1); lathe('edge', 10, 40, {}, [-17.5, -62, 18], [0, -1, 0], [0, 4], [6, 4]);

my ($out, $png) = @ARGV; emit($out);
{ open my $h, '<', $out or die; local $/; my $t = <$h>; close $h; $t =~ s/#include "vehicle_models.h"/#include "gun_models.h"/; $t =~ s/make_vehicle_models/make_gun_models/; open $h, '>:raw', $out or die; print $h $t; }
(my $hf = $out) =~ s/\.c$/.h/; { open my $h, '<', $hf or die; local $/; my $t = <$h>; close $h; my ($e) = $t =~ /(extern .*;\n)/s; open $h, '>:raw', $hf or die; print $h "#ifndef GUN_MODELS_H\n#define GUN_MODELS_H\n\n#include \"vehicle_models.h\"\n\n", join('', map { "extern Gfx ${_}_dl[];\n" } sort keys %P), "\n#endif\n"; }
if ($png) { sheet(620, 300, 2, 6); my $r = 0;
  for my $g ([qw(ak_body ak_mag ak_bolt)], [qw(launcher_body grenade)], [qw(shotgun_body shotgun_pump gunshell)], [qw(revolver_body)], [qw(flamer_body)], [qw(flamer_tanks)]) { my @s = map { @{ $P{$_} } } @$g; push @s, map { my $t = $_; [(map { [$_->[0], $_->[1] + 13, $_->[2]] } @$t[0 .. 2]), @$t[3 .. 5]] } @{ $P{launcher_drum} } if $r == 1; push @s, place("revolver_cylinder", 0, 21, 0), place("revolver_hammer", 0, 27, -9) if $r == 3; my $o = $r == 1 ? -26 : -46;
    @s = map { my $t = $_; [(map { [$t->[$_][0], $t->[$_][1], $t->[$_][2] + $o] } 0 .. 2), @$t[3 .. 5]] } @s;
    put(\@s, 420, 4, 0, $r, 1.57, .05, 1100); put(\@s, 420, 4, 1, $r, -.75, .3, 1100); $r++ } save($png); }
# With a third argument, also renders for the icons (tools/make_gun_icons.ps1), 512 x 512
if (my $dir = $ARGV[2]) { my $i = 0;
  for my $g (['ak', .62, qw(ak_body ak_mag ak_bolt)], ['launcher', .5, qw(launcher_body)], ["shotgun", .62, qw(shotgun_body shotgun_pump)], ["revolver", .5, qw(revolver_body)], ["flamer", .62, qw(flamer_body)]) { my ($name, $a, @p) = @$g; my ($c, $s) = (cos $a, sin $a);
    my $r = sub { my ($x, $y, $z) = @{ $_[0] }; [$x, $y * $c + $z * $s, $z * $c - $y * $s] }; my $o = $name eq 'ak' ? 38 : $name eq "revolver" ? 42 : $name eq "flamer" ? 58: $name eq 'launcher' ? 26 : 46;
    my @s = map { my $t = $_; [(map { my $v = $t->[$_]; $r->([$v->[0], $v->[1], $v->[2] - $o]) } 0 .. 2), [map { $r->($_) } @{ $t->[3] }], @$t[4 .. 5]] } (map { @{ $P{$_} } } @p), $name eq 'launcher' ? map { my $t = $_; [(map { [$_->[0], $_->[1] + 13, $_->[2]] } @$t[0 .. 2]), @$t[3 .. 5]] } @{ $P{launcher_drum} } : $name eq "revolver" ? (place("revolver_cylinder", 0, 21, 0), place("revolver_hammer", 0, 27, -9)) : ();
    sheet(512, 512, 1, 1); put(\@s, 900, 0, 0, 0, 1.57, 0, 2000); open my $h, '>:raw', "$dir/$name.raw" or die; print $h raw(); close $h } }
