#!/usr/bin/perl
# Makes the cries of townswomen, guards and other men: a small model of a voice, nothing is recorded. The vocal cords make a buzz
# and breath, and the mouth filters that. Every cry is a list of moments: time, sound, pitch, loudness, breath, roughness.
# Everyone has one voice for all of his cries: there are five for women (w1 to w5) and five for men (m1 to m5).
# Usage: make_voices.pl <folder for .wav files> [<output .c> [<voice>|join]]
# All of it takes a few minutes. With the name of a voice only that one is made, and "join" writes the .c from what is in the folder.
use strict; use warnings; my ($folder, $out, $part) = @ARGV; $part //= ''; my $game = 14000; my $rate = 22050; my $over = 2; my $fast = $rate * $over; my $pi2 = 6.283185307;
sub tanh { my $e = exp(2 * ($_[0] > 9 ? 9 : $_[0] < -9 ? -9 : $_[0])); ($e - 1) / ($e + 1) }
# The mouth: the five resonances of each sound. The third value says how much of it is voice, and the last one is hissing.
my %sound = ( # woman, man, voice, hiss
  a => [[930, 1480, 2850, 4150, 5200], [760, 1220, 2550, 3500, 4500], 1, 0], A => [[980, 1950, 2950, 4200, 5200], [720, 1720, 2500, 3550, 4500], 1, 0],
  i => [[430, 2750, 3400, 4300, 5300], [310, 2250, 2950, 3600, 4600], 1, 0], e => [[650, 2300, 3050, 4200, 5200], [540, 1840, 2500, 3500, 4500], 1, 0],
  o => [[620, 1050, 2800, 4050, 5100], [500, 880, 2450, 3400, 4400], 1, 0],  u => [[430, 950, 2750, 4000, 5000], [340, 880, 2300, 3350, 4400], 1, 0],
  '@' => [[680, 1450, 2850, 4100, 5100], [560, 1280, 2450, 3450, 4450], 1, 0], h => [[800, 1500, 2850, 4100, 5100], [650, 1300, 2500, 3500, 4500], .05, 0],
  r => [[560, 1350, 1900, 3900, 5000], [470, 1200, 1650, 3300, 4400], .8, 0], n => [[300, 1150, 2700, 4000, 5000], [260, 1050, 2300, 3300, 4400], .45, 0],
  m => [[280, 950, 2500, 3900, 5000], [240, 850, 2150, 3300, 4400], .4, 0],  f => [[500, 1300, 2800, 4300, 5300], [420, 1150, 2500, 4000, 5000], 0, .16],
  k => [[500, 2000, 2700, 4100, 5100], [400, 1700, 2300, 3500, 4500], 0, .5], g => [[350, 1900, 2600, 4000, 5000], [300, 1600, 2200, 3400, 4400], .25, 0],
  y => [[330, 2700, 3400, 4300, 5300], [280, 2200, 2900, 3600, 4600], .8, 0], w => [[350, 800, 2600, 4000, 5000], [300, 700, 2200, 3300, 4400], .8, 0]);
sub voice { my ($man, $seed, $o, @at) = @_; srand($seed); my $len = $at[-1][0]; my $n = int($len * $fast); my @x; my ($phase, $drift, $slow, $tone, $noise, $last, $flip, $weak, $shake) = (0) x 9; my @m = map { [0, 0] } 1 .. 5; my @c; my $k = 0; my $tilt = $o->{tilt} // .55; my $open = $o->{open} // .58; my $size = $o->{size} // 1; my @mouth = map { $size * $_ } ($o->{f1} // 1, $o->{f2} // 1, 1, 1, 1);
  my $high = 1; my $mid = 0; $mid += log($_->[2]) / @at for @at; # No two people say it in the same way: a bit longer or shorter, higher or lower. And nobody whistles, so very high ones are held back below.
  if ($o->{pitch}) { my $slowly = ($o->{long} // 1) * (.95 + rand(.1)); $high = $o->{pitch} * (.97 + rand(.06)); $len = 0; @at = map { my @m = @$_; $m[0] *= $slowly * ($m[0] == $at[-1][0] ? 1 : .97 + rand(.06)); $m[2] = exp($mid + (log($m[2]) - $mid) * ($o->{wide} // 1)) * (.98 + rand(.04)); $m[4] = $m[4] + ($o->{air} // 0) * $m[3]; $m[5] += ($o->{rough} // 0) * $m[3]; $_ = $_ < 0 ? 0 : $_ > 1 ? 1 : $_ for @m[4, 5]; \@m } @at; $at[$_][0] <= $at[$_ - 1][0] and $at[$_][0] = $at[$_ - 1][0] + .01 for 1 .. $#at; $len = $at[-1][0]; $n = int($len * $fast) }
  my ($p0, $amp, $breath, $rough, $voiced, $hiss) = (0) x 6; my $dc = 0; my $hy = 0;
  for my $i (0 .. $n - 1) { my $t = $i / $fast;
    if ($i % 48 == 0) { $k++ while $k < $#at - 1 && $t >= $at[$k + 1][0]; my ($a, $b) = @at[$k, $k + 1]; my $s = ($t - $a->[0]) / (($b->[0] - $a->[0]) || 1); $s = $s < 0 ? 0 : $s > 1 ? 1 : $s; my $c = $s * $s * (3 - 2 * $s);
      $p0 = $a->[2] * ($b->[2] / $a->[2]) ** $c * $high; my $most = $man ? 460 : 1120; $p0 = $most + ($p0 - $most) * .35 if $p0 > $most; $amp = $a->[3] + ($b->[3] - $a->[3]) * $s; $breath = $a->[4] + ($b->[4] - $a->[4]) * $s; $rough = $a->[5] + ($b->[5] - $a->[5]) * $s; my ($u, $v) = ($sound{ $a->[1] }, $sound{ $b->[1] }); $voiced = $u->[2] + ($v->[2] - $u->[2]) * $c; $hiss = $u->[3] + ($v->[3] - $u->[3]) * $c;
      $slow += (rand(2) - 1 - $slow) * .03; $shake += $pi2 * ($o->{shake} // 6.5) * 48 / $fast * (1 + .3 * $slow);
      for my $f (0 .. 4) { my $hz = ($u->[$man][$f] + ($v->[$man][$f] - $u->[$man][$f]) * $c) * $mouth[$f]; $hz = $p0 * 1.03 if $f == 0 && $hz < $p0 * 1.03; # A loud voice opens the mouth further for a high note.
        my $w = (70, 95, 130, 210, 290)[$f] * (1 + $breath * .8) * ($man ? .9 : 1.15); $w = $hz * .11 if $f == 0 && $w < $hz * .11; my $r = exp(-3.14159265 * $w / $fast); my $b1 = 2 * $r * cos($pi2 * $hz / $fast); my $c1 = -$r * $r; $c[$f] = [1 - $b1 - $c1, $b1, $c1] } }
    $drift += (rand(2) - 1 - $drift) * .004; my $hz = $p0 * (1 + $drift * 1.1 * (.25 + $rough) + sin($shake) * ($o->{depth} // .012) + $slow * .05); $phase += $hz / $fast;
    if ($phase >= 1) { $phase -= 1; $flip ^= 1; $weak = 1 - $rough * (($flip ? .55 : 0) + rand(.5)) } # Hoarse: every other beat of the vocal cords is weaker.
    my $g = 0; if ($phase < $open) { my $q = $phase / $open; $g = (2 * $q - 3 * $q * $q) * $weak } $tone += ($g - $tone) * $tilt; my $white = rand(2) - 1; $noise += ($white - $noise) * .6; my $air = $noise * $breath * ($phase < $open ? 1 : .35) * .55;
    my $y = ($tone * $voiced * 1.5 + $air + $noise * $hiss * .2) * $amp; for my $f (0 .. 4) { my $m = $m[$f]; my $z = $c[$f][0] * $y + $c[$f][1] * $m->[0] + $c[$f][2] * $m->[1]; $m->[1] = $m->[0]; $m->[0] = $z; $y = $z } $y += $white * $hiss * $amp * .035;
    my $d = $y - $last; $last = $y; $x[$i] = $d + $y * .12 } # Out of the mouth: more of the high tones
  my @y; my ($l1, $l2) = (0, 0); for my $i (0 .. $n - 1) { $l1 += ($x[$i] - $l1) * .72; $l2 += ($l1 - $l2) * .72; push @y, $l2 if $i % $over == 0 }
  # As loud as it would be with a microphone that turns itself down
  my $peak = 1e-9; for (@y) { $peak = abs $_ if abs $_ > $peak } my $e = 0; for (@y) { my $a = abs($_) / $peak; $e += ($a - $e) * ($a > $e ? .05 : .0012); $_ = tanh(($o->{drive} // 1.7) * $_ / $peak * ($e + .06) ** -.38) }
  # Clear instead of muffled
  { my $l = 0; my $k = 1 - exp(-$pi2 * 2300 / $rate); for (@y) { $l += ($_ - $l) * $k; $_ += ($_ - $l) * ($o->{clear} // 1.5) } }
  # A little of the walls around
  my @dry = @y; for my $r ([.019, .10, .35], [.031, .08, .28], [.047, .05, .2]) { my $l = 0; my $s = int($r->[0] * $rate); for my $i ($s .. $#y) { $l += ($dry[$i - $s] - $l) * $r->[2]; $y[$i] += $l * $r->[1] } }
  $peak = 1e-9; for (@y) { $peak = abs $_ if abs $_ > $peak } my $fade = int(.03 * $rate); my $c = @y; for my $i (0 .. $#y) { my $v = $y[$i] / $peak; $v *= $i / 40 if $i < 40; $v *= ($c - $i) / $fade if $c - $i < $fade; $y[$i] = int($v * 30000) } push @y, 0 while @y % 16; \@y }
my @cries; sub add { my ($name, @rest) = @_; push @cries, [$name, @rest] }
# How high, how big the mouth is and what shape it has, how the cords close (open, tilt), and how hoarse and breathy it all is
my @voices = (
  ['w1', 0, 'Clear', { pitch => 1, size => 1, open => .55 }],
  ['w2', 0, 'Low and warm', { pitch => .79, size => .89, f1 => 1.04, open => .64, tilt => .42, air => .06, long => 1.07, wide => .9 }],
  ['w3', 0, 'Young and bright', { pitch => 1.2, size => 1.1, open => .52, tilt => .68, long => .92, wide => 1.12 }],
  ['w4', 0, 'Hoarse', { pitch => .89, size => .97, f2 => .9, open => .58, rough => .3, air => .14, long => 1.03 }],
  ['w5', 0, 'Sharp, through the nose', { pitch => 1.09, size => 1.02, f1 => .82, f2 => 1.15, open => .4, tilt => .78, long => .97, wide => 1.05 }],
  ['m1', 1, 'Strong', { pitch => 1, size => 1, open => .5, tilt => .6 }],
  ['m2', 1, 'Big and deep', { pitch => .75, size => .87, f1 => 1.03, open => .5, tilt => .55, rough => .06, long => 1.08, wide => .92 }],
  ['m3', 1, 'Young', { pitch => 1.27, size => 1.1, open => .56, tilt => .6, rough => -.12, long => .92, wide => 1.08 }],
  ['m4', 1, 'Gravel', { pitch => .87, size => .96, f2 => .9, open => .46, tilt => .62, rough => .3, air => .12, long => 1.02 }],
  ['m5', 1, 'Sharp, through the nose', { pitch => 1.14, size => 1.02, f1 => .82, f2 => 1.16, open => .38, tilt => .8, long => .96, wide => 1.05 }]);
# Women
add('woman_hurt_1', 'Ah!', 0, 1, {}, [0, 'h', 420, .3, .9, 0], [.035, 'a', 520, 1, .3, .1], [.12, 'a', 560, 1, .15, .15], [.24, 'a', 410, .5, .3, .1], [.34, '@', 330, 0, .6, 0]);
add('woman_hurt_2', 'Ow!', 0, 2, {}, [0, 'a', 400, .5, .2, 0], [.05, 'a', 540, 1, .15, .1], [.16, 'a', 500, .95, .15, .1], [.28, 'u', 350, .6, .25, .05], [.4, 'u', 280, 0, .5, 0]);
add('woman_hurt_3', 'Eek!', 0, 3, {depth => .02}, [0, 'i', 640, .4, .2, 0], [.04, 'i', 880, 1, .15, .1], [.17, 'i', 960, 1, .2, .15], [.23, 'i', 900, .7, .3, .1], [.25, 'k', 700, .02, .2, 0], [.285, 'k', 600, .9, .6, 0], [.33, 'h', 500, 0, .6, 0]);
add('woman_hurt_4', 'Ugh!', 0, 4, {}, [0, '@', 300, .4, .3, .2], [.04, '@', 370, 1, .25, .45], [.14, '@', 330, .9, .3, .5], [.24, 'g', 250, .35, .4, .3], [.31, 'g', 220, 0, .5, 0]);
add('woman_hurt_5', 'Oh!', 0, 5, {}, [0, 'h', 420, .25, .8, 0], [.05, 'o', 520, 1, .35, .05], [.13, 'o', 480, .9, .3, .05], [.27, 'u', 360, .4, .5, 0], [.38, 'u', 320, 0, .8, 0]);
add('woman_hurt_6', 'Aïe!', 0, 6, {}, [0, 'A', 460, .6, .3, 0], [.05, 'A', 600, 1, .15, .15], [.17, 'A', 660, 1, .15, .2], [.27, 'i', 540, .7, .25, .1], [.4, 'i', 400, 0, .5, 0]);
add('woman_scream_1', 'Aaaah!', 0, 7, {shake => 7, depth => .022, drive => 2.2}, [0, 'h', 560, .3, .7, 0], [.06, 'A', 880, .9, .25, .2], [.2, 'a', 1060, 1, .2, .3], [.65, 'A', 1020, 1, .25, .4], [.9, 'a', 820, .7, .35, .3], [1.05, '@', 560, 0, .7, 0]);
add('woman_scream_2', 'Eeeek!', 0, 8, {shake => 8.5, depth => .03, drive => 2.1}, [0, 'i', 780, .4, .3, 0], [.07, 'i', 1240, 1, .2, .15], [.45, 'i', 1330, 1, .2, .25], [.66, 'e', 1180, .9, .3, .3], [.82, 'e', 800, 0, .6, .1]);
add('woman_scream_3', 'Nooo!', 0, 9, {shake => 6, depth => .025, drive => 2}, [0, 'n', 440, .7, .1, 0], [.09, 'n', 520, .8, .1, 0], [.15, 'o', 700, 1, .2, .15], [.45, 'o', 760, 1, .2, .3], [.75, 'u', 620, .8, .3, .3], [.98, 'u', 400, 0, .6, .1]);
add('woman_scream_4', 'Waaah!', 0, 10, {shake => 9, depth => .04, drive => 2.2}, [0, 'w', 480, .5, .2, 0], [.07, 'a', 760, 1, .2, .3], [.22, 'A', 940, 1, .2, .45], [.4, 'a', 800, .8, .3, .5], [.52, 'A', 980, 1, .25, .4], [.76, 'A', 860, .8, .35, .4], [.95, '@', 540, 0, .7, 0]);
add('woman_scream_5', 'Iiiyaa!', 0, 11, {shake => 7.5, depth => .025, drive => 2.2}, [0, 'y', 700, .5, .2, 0], [.09, 'i', 1050, 1, .2, .1], [.22, 'A', 1180, 1, .2, .3], [.6, 'a', 1100, 1, .25, .4], [.86, '@', 700, 0, .6, .1]);
add('woman_death_1', 'Aaah...', 0, 12, {depth => .03, shake => 5}, [0, 'a', 520, .8, .25, .2], [.1, 'a', 620, 1, .2, .3], [.4, 'a', 460, .75, .35, .4], [.75, '@', 300, .4, .7, .4], [1.05, 'h', 230, .12, 1, .2], [1.2, 'h', 210, 0, 1, 0]);
add('woman_death_2', 'Uhhh...', 0, 13, {}, [0, 'h', 340, .3, .9, 0], [.07, '@', 420, 1, .4, .3], [.3, '@', 330, .8, .5, .5], [.65, 'o', 250, .4, .8, .5], [.95, 'h', 200, .1, 1, .2], [1.1, 'h', 190, 0, 1, 0]);
add('woman_death_3', 'Ah, ah...', 0, 14, {}, [0, 'h', 420, .4, .8, 0], [.05, 'a', 540, 1, .3, .2], [.16, 'a', 440, .3, .6, .1], [.23, 'h', 380, .12, 1, 0], [.3, 'a', 430, .8, .5, .3], [.5, '@', 320, .45, .7, .4], [.85, 'h', 230, .08, 1, .2], [1, 'h', 210, 0, 1, 0]);
add('woman_death_4', 'Hkk...', 0, 15, {}, [0, 'a', 500, .7, .3, .2], [.05, 'A', 640, 1, .25, .35], [.15, 'a', 560, .8, .35, .5], [.2, 'k', 420, .03, .4, .2], [.25, '@', 330, .5, .8, .5], [.42, 'h', 260, .22, 1, .3], [.7, 'h', 210, 0, 1, 0]);
# Men. Guards are big, and shout from the chest.
add('man_hurt_1', 'Argh!', 1, 21, {}, [0, 'a', 150, .5, .3, .2], [.05, 'a', 235, 1, .25, .45], [.17, 'a', 220, 1, .25, .6], [.29, 'r', 165, .6, .35, .6], [.42, 'g', 120, 0, .5, .3]);
add('man_hurt_2', 'Oof!', 1, 22, {}, [0, 'u', 140, .5, .4, .1], [.04, 'u', 190, 1, .35, .3], [.13, 'u', 150, .8, .4, .3], [.19, 'f', 120, .5, .9, 0], [.31, 'f', 110, 0, .9, 0]);
add('man_hurt_3', 'Ow!', 1, 23, {}, [0, 'a', 180, .6, .2, 0], [.05, 'a', 300, 1, .15, .2], [.17, 'a', 280, 1, .15, .25], [.29, 'u', 190, .6, .25, .15], [.41, 'u', 140, 0, .5, 0]);
add('man_hurt_4', 'Gah!', 1, 24, {}, [0, 'g', 140, .3, .2, 0], [.03, 'k', 160, .6, .5, 0], [.05, 'A', 230, 1, .3, .4], [.16, 'a', 250, 1, .3, .55], [.27, 'a', 170, .5, .5, .4], [.36, 'h', 130, 0, 1, 0]);
add('man_hurt_5', 'Hngh!', 1, 25, {}, [0, 'h', 130, .15, .8, 0], [.05, 'n', 170, 1, .4, .5], [.2, 'n', 185, 1, .4, .7], [.3, 'g', 130, .5, .5, .6], [.38, 'g', 110, 0, .5, .3]);
add('man_hurt_6', 'Uhh!', 1, 26, {}, [0, 'h', 150, .3, .9, 0], [.05, '@', 210, 1, .35, .3], [.15, '@', 190, .9, .35, .45], [.28, '@', 130, .4, .6, .4], [.38, 'h', 110, 0, 1, 0]);
add('man_scream_1', 'Aaaargh!', 1, 27, {shake => 6.5, depth => .02, drive => 2.3}, [0, 'a', 210, .6, .3, .2], [.08, 'a', 380, 1, .2, .4], [.35, 'A', 430, 1, .25, .65], [.65, 'a', 390, 1, .3, .7], [.88, 'r', 260, .6, .4, .6], [1.05, 'g', 150, 0, .5, .3]);
add('man_scream_2', 'Waaah!', 1, 28, {shake => 8, depth => .035, drive => 2.2}, [0, 'w', 220, .5, .2, 0], [.08, 'a', 420, 1, .2, .3], [.3, 'A', 520, 1, .2, .45], [.6, 'a', 460, .95, .3, .5], [.82, '@', 280, 0, .6, .2]);
add('man_scream_3', 'Noooo!', 1, 29, {shake => 5.5, depth => .02, drive => 2.1}, [0, 'n', 160, .8, .1, 0], [.1, 'n', 190, .9, .1, .1], [.17, 'o', 300, 1, .2, .35], [.5, 'o', 340, 1, .25, .5], [.8, 'u', 260, .8, .3, .5], [1.05, 'u', 150, 0, .6, .2]);
add('man_scream_4', 'Heeelp!', 1, 30, {shake => 7, depth => .02, drive => 2.2}, [0, 'h', 240, .4, 1, 0], [.07, 'e', 380, 1, .2, .3], [.35, 'e', 440, 1, .2, .45], [.52, 'o', 360, .8, .2, .4], [.6, 'm', 280, .3, .2, .1], [.64, 'k', 200, .02, .3, 0], [.67, 'f', 180, .5, .8, 0], [.73, 'h', 150, 0, 1, 0]);
add('man_death_1', 'Aaargh...', 1, 31, {}, [0, 'a', 220, .8, .3, .4], [.1, 'a', 270, 1, .25, .55], [.4, 'a', 200, .8, .4, .7], [.75, 'r', 120, .5, .6, .8], [1.05, 'h', 85, .15, 1, .5], [1.2, 'h', 80, 0, 1, 0]);
add('man_death_2', 'Uuugh...', 1, 32, {}, [0, '@', 170, .6, .3, .3], [.08, '@', 205, 1, .3, .6], [.4, 'u', 140, .7, .5, .8], [.75, 'g', 95, .4, .6, .9], [1.0, 'h', 80, .1, 1, .4], [1.1, 'h', 78, 0, 1, 0]);
add('man_death_3', 'Hah... uh...', 1, 33, {}, [0, 'h', 200, .5, 1, .1], [.06, 'a', 240, 1, .4, .4], [.2, 'a', 170, .35, .7, .4], [.29, 'h', 140, .12, 1, 0], [.38, '@', 160, .75, .5, .6], [.62, 'o', 110, .35, .8, .7], [.95, 'h', 82, 0, 1, .2]);
add('man_death_4', 'Gkh...', 1, 38, {}, [0, 'A', 230, .8, .3, .4], [.06, 'A', 290, 1, .25, .6], [.16, 'a', 240, .8, .35, .7], [.21, 'k', 180, .03, .4, .3], [.26, 'r', 130, .55, .7, .8], [.45, 'g', 95, .3, .8, .8], [.75, 'h', 80, 0, 1, .2]);
add('man_attack_1', 'Hyaah!', 1, 34, {drive => 2}, [0, 'h', 200, .4, .9, 0], [.05, 'y', 250, .8, .2, .1], [.12, 'a', 340, 1, .2, .35], [.3, 'a', 310, 1, .25, .45], [.45, 'a', 200, 0, .5, .2]);
add('man_attack_2', 'Hah!', 1, 35, {drive => 2}, [0, 'h', 170, .5, 1, 0], [.045, 'a', 250, 1, .25, .35], [.14, 'a', 240, .95, .25, .4], [.26, 'h', 150, 0, .9, .1]);
add('man_attack_3', 'Hey!', 1, 36, {drive => 2}, [0, 'h', 190, .4, .9, 0], [.045, 'e', 290, 1, .15, .2], [.16, 'e', 300, 1, .15, .25], [.3, 'i', 210, .55, .25, .15], [.4, 'i', 160, 0, .5, 0]);
add('man_attack_4', 'Raah!', 1, 37, {drive => 2.3}, [0, 'r', 170, .6, .2, .3], [.07, 'r', 210, .9, .2, .5], [.13, 'a', 300, 1, .25, .65], [.36, 'A', 280, 1, .3, .75], [.52, 'a', 170, 0, .5, .4]);
# From 22050 Hz to what the game gets
sub resample { my ($x) = @_; my $n = int(@$x * $game / $rate); my $cut = 6600 / $rate * 2; my @y; my %w; for my $i (0 .. $n - 1) { my $at = $i * $rate / $game; my $j = int $at; my $w = $w{ sprintf '%.4f', $at - $j } ||= do { my $f = $at - $j; [map { my $d = $_ - $f; my $p = 3.14159265 * $d; ($p ? sin($p * $cut) / $p : $cut) * (.5 + .5 * cos($p / 16)) } -15 .. 16] }; my $s = 0; for my $k (0 .. 31) { my $q = $j + $k - 15; $s += $x->[$q] * $w->[$k] if $q >= 0 && $q < @$x } push @y, $s } \@y }
# The mixer of the game makes it duller, see make_gun_sounds.pl. This is the opposite of that, in one go.
sub kernel { my $x = abs $_[0]; my ($B, $C) = (.6, .2); $x < 1 ? ((12 - 9 * $B - 6 * $C) * $x ** 3 + (-18 + 12 * $B + 6 * $C) * $x ** 2 + 6 - 2 * $B) / 6 : $x < 2 ? ((-$B - 6 * $C) * $x ** 3 + (6 * $B + 30 * $C) * $x ** 2 + (-12 * $B - 48 * $C) * $x + 8 * $B + 24 * $C) / 6 : 0 }
my @mixer; { my $sum = 0; for my $t (-5 .. 5) { my $v = 0; for my $j (0 .. 63) { my $w = ($j + .5) / 64 * 3.14159265; my $k = 0; $k += kernel(($_ + .5) / 32) * cos($w * ($_ + .5) / 32) / 16 for 0 .. 63; $v += $k * cos($w * $t) / 64 } push @mixer, $v; $sum += $v } $_ /= $sum for @mixer }
sub fir { my ($x, $k) = @_; my $h = $#$k / 2; my @p = ((0) x $h, @$x, (0) x $h); my @y; for my $i (0 .. $#$x) { my $s = 0; $s += $p[$i + $_] * $k->[$_] for 0 .. $#$k; push @y, $s } \@y }
my @bright; { my @one = (0) x 33; $one[16] = 1; my @y = @one; for (1 .. 9) { my $m = fir(\@y, \@mixer); $y[$_] += $one[$_] - $m->[$_] for 0 .. 32 } @bright = @y[4 .. 28] }
# How loud the loudest twentieth of a second is
sub loudness { my ($x) = @_; my $q = $game / 20; my ($s, $best) = (0, 0); for my $i (0 .. $#$x) { $s += $x->[$i] ** 2; $s -= $x->[$i - $q] ** 2 if $i >= $q; $best = $s if $s > $best } sqrt($best / $q) }
# Four predictors: each new sample is guessed from the last two. The same ones as in make_gun_sounds.pl
my @coef = ([0, 0], [.94, 0], [1.72, -.76], [1.92, -.935]); my @book;
for my $c (@coef) { my @rows; for my $s ([1, 0], [0, 1]) { my ($a, $b) = @$s; my @r; for (1 .. 8) { my $v = $c->[0] * $b + $c->[1] * $a; push @r, int($v * 2048 + ($v < 0 ? -.5 : .5)); ($a, $b) = ($b, $v) } push @rows, \@r } push @book, \@rows }
sub below { my $i = int($_[0]); $i > $_[0] ? $i - 1 : $i }
sub encode { my ($x) = @_; my (@data, @dec); my ($p2, $p1) = (0, 0);
  for (my $f = 0; $f < @$x; $f += 16) { my $best;
    for my $p (0 .. 3) { my ($r1, $r2) = @{ $book[$p] }; my ($a, $b) = ($p2, $p1); my $most = 1; for my $i (0 .. 15) { my $v = $x->[$f + $i]; my $d = abs($v - $coef[$p][0] * $b - $coef[$p][1] * $a); $most = $d if $d > $most; ($a, $b) = ($b, $v) }
      my $about = int(log($most / 7.5) / log(2) + 1); for my $scale ($about - 2 .. $about + 1) { next if $scale < 0 || $scale > 12; my ($a, $b) = ($p2, $p1); my (@nib, @o); my $err = 0;
        for my $v (0, 8) { my @ix; for my $i (0 .. 7) { my $acc = $r1->[$i] * $a + $r2->[$i] * $b; $acc += $r2->[$i - 1 - $_] * $ix[$_] for 0 .. $i - 1; my $q = ($x->[$f + $v + $i] - $acc / 2048) / (1 << $scale); $q = int($q + ($q < 0 ? -.5 : .5)); $q = -8 if $q < -8; $q = 7 if $q > 7; push @nib, $q & 15; $ix[$i] = $q * (1 << $scale); my $s = below(($acc + $ix[$i] * 2048) / 2048); $s = $s < -32768 ? -32768 : $s > 32767 ? 32767 : $s; push @o, $s; $err += ($s - $x->[$f + $v + $i]) ** 2 } ($a, $b) = @o[-2, -1]; last if $best && $err >= $best->[0] }
        next if @o < 16; $best = [$err, $p, $scale, \@nib, \@o] if !$best || $err < $best->[0] } }
    my (undef, $p, $scale, $nib, $o) = @$best; push @data, ($scale << 4) | $p; push @data, ($nib->[$_ * 2] << 4) | $nib->[$_ * 2 + 1] for 0 .. 7; push @dec, @$o; ($p2, $p1) = @$o[14, 15] } (\@data, \@dec) }
sub wav { my ($file, $x) = @_; my $data = pack('s<*', @$x); open my $h, '>:raw', $file or die "$file: $!"; print $h 'RIFF', pack('V', 36 + length $data), 'WAVEfmt ', pack('VvvVVvv', 16, 1, 1, $game, $game * 2, 2, 16), 'data', pack('V', length $data), $data; close $h }
my $lead = 80; # The game fades every sound in, so there is some silence for that.
my %kinds = (hurt => 0, scream => 1, death => 2, attack => 3); sub name { my ($voice, $cry) = @_; (my $n = $cry->[0]) =~ s/^\w+?_/$voice->[0]_/; $n }
mkdir $folder; if ($part ne 'join') { my $v = 0; for my $voice (@voices) { $v++; next if $part && $part ne $voice->[0];
  for my $cry (@cries) { my ($name, $what, $man, $seed, $o, @at) = @$cry; next if $man != $voice->[1]; my %o = (%{ $voice->[3] }, %$o); my $x = fir(resample(voice($man, $seed + 1000 * $v, \%o, @at)), \@bright);
    # All of them are as loud as each other, but never louder than what fits.
    my $peak = 1; for (@$x) { $peak = abs $_ if abs $_ > $peak } pop @$x while @$x > 400 && abs($x->[-1]) < $peak * .012; # Nobody hears the last breath.
    my $g = 9500 / loudness($x); $g = 29000 / $peak if $g > 29000 / $peak; my $n = @$x; for my $i (0 .. $n - 1) { my $e = $n - 1 - $i; my $q = $x->[$i] * $g * ($i < 70 ? $i / 70 : 1) * ($e < 160 ? $e / 160 : 1); $x->[$i] = int($q + ($q < 0 ? -.5 : .5)) } unshift @$x, (0) x $lead; push @$x, 0 while @$x % 16;
    my ($data, $dec) = encode($x); my ($sig, $noise) = (0, 1); for (0 .. $#$x) { $sig += $x->[$_] ** 2; $noise += ($x->[$_] - $dec->[$_]) ** 2 }
    my $file = "$folder/" . name($voice, $cry); open my $h, '>:raw', "$file.adp" or die; print $h pack('C*', @$data); close $h;
    my $heard = fir($dec, \@mixer); $_ = $_ > 32767 ? 32767 : $_ < -32768 ? -32768 : int $_ for @$heard; wav("$file.wav", [@$heard[$lead .. $#$heard]]); # As the game plays it
    printf "%s %.2f s, signal to noise %.1f dB\n", name($voice, $cry), @$dec / $game, 10 * log($sig / $noise) / log(10) } } }
open my $list, '>:raw', "$folder/list.txt"; for my $voice (@voices) { for my $cry (@cries) { print $list join("\t", name($voice, $cry), $cry->[1], $voice->[2]), "\n" if $cry->[2] == $voice->[1] } } close $list;
exit if !$out || $part && $part ne 'join';
# For the game: all voices one after the other, and where each cry starts
my (@data, @table, @first); for my $man (0, 1) { my @mine = grep { $_->[1] == $man } @voices; my @said = sort { $kinds{ ($a->[0] =~ /_(\w+)_/)[0] } <=> $kinds{ ($b->[0] =~ /_(\w+)_/)[0] } } grep { $_->[2] == $man } @cries; my @count = (0) x 4; $count[$kinds{ ($_->[0] =~ /_(\w+)_/)[0] }]++ for @said; push @first, \@count;
  for my $voice (@mine) { my $rows = ''; for my $cry (@said) { open my $h, '<:raw', "$folder/" . name($voice, $cry) . '.adp' or die name($voice, $cry) . " isn't there yet\n"; local $/; my @d = unpack 'C*', <$h>; $rows .= sprintf "    { %d, %d }, // %s\n", scalar @data, @d / 9 * 16, $cry->[1] =~ s/[^ -~]+/i/gr; push @data, @d } push @table, [$voice->[0], $voice->[2], $rows, scalar @said] } }
my $most = 0; for (@table) { while ($_->[2] =~ /, (\d+) \}/g) { $most = $1 if $1 > $most } }
open my $h, '>:raw', $out or die; print $h "// Made by tools/make_voices.pl\n#include \"voice_data.h\"\n\nconst u8 gVoiceSamples[] = {\n"; while (my @row = splice(@data, 0, 36)) { print $h '    ', join(',', @row), ",\n" } print $h "};\n\n";
for my $man (0, 1) { my @mine = grep { ($_->[0] =~ /^m/ ? 1 : 0) == $man } @table; my $n = $mine[0][3]; printf $h "const VoiceCry g%sCries[%s_VOICES][%s_CRIES] = {\n", $man ? ('Man', 'MAN', 'MAN') : ('Woman', 'WOMAN', 'WOMAN'); for (@mine) { print $h "    { // $_->[1]\n", $_->[2] =~ s/^/    /gmr, "    },\n" } print $h "};\n\n" }
printf $h "// Hurt, screaming, dying and attacking, in the order of CryType\nconst u8 gCryCounts[2][4] = { { %s }, { %s } };\n", map { join ', ', @$_ } @first; close $h;
(my $header = $out) =~ s/\.c$/.h/; open $h, '>:raw', $header or die; my @n = map { my $m = $_; scalar grep { $_->[1] == $m } @voices } 0, 1; my @c = map { my $s = 0; $s += $_ for @$_; $s } @first;
print $h <<"H"; close $h;
#ifndef VOICE_DATA_H
#define VOICE_DATA_H

#include "global.h"

// Made by tools/make_voices.pl: the cries of everyone who has no voice of their own in the game

#define VOICE_RATE $game.0f
#define VOICE_MAX_SAMPLES $most // Of the longest cry
#define WOMAN_VOICES $n[0]
#define WOMAN_CRIES $c[0] // Of each voice
#define MAN_VOICES $n[1]
#define MAN_CRIES $c[1]

typedef struct {
    s32 offset; // In gVoiceSamples. 9 bytes for every 16 samples, with the predictors in gEngineSoundBook
    s32 sampleCount;
} VoiceCry;

extern const u8 gVoiceSamples[];
extern const VoiceCry gWomanCries[WOMAN_VOICES][WOMAN_CRIES];
extern const VoiceCry gManCries[MAN_VOICES][MAN_CRIES];
extern const u8 gCryCounts[2][4]; // Of women and men, by CryType. The cries of a voice are in this order too.

#endif
H
