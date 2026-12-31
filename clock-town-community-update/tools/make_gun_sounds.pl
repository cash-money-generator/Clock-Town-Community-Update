#!/usr/bin/perl
# Makes the gun sounds, in the game's own compressed format (see make_engine_sound.pl, which has the same predictors).
# Usage: make_gun_sounds.pl <output .c> [<folder for .wav files>]
use strict; use warnings;
use FindBin '$Bin'; my ($out, $raw) = @ARGV; srand(47);
my $rate = 22050; my $pi2 = 6.2831853;
sub tanh { my $e = exp(2 * ($_[0] > 9 ? 9 : $_[0] < -9 ? -9 : $_[0])); ($e - 1) / ($e + 1) }
sub silence { [(0) x int($_[0] * $rate)] }
# Noise through a low and a high cut that both move down while it fades
sub noise { my ($x, $at, $loud, $len, $hi0, $hi1, $lo, $attack) = @_; my ($a, $b, $c, $h) = (0) x 4; my $o = int($at * $rate); $attack ||= 0;
  for my $i (0 .. int($len * 6 * $rate)) { last if $o + $i >= @$x; my $t = $i / $rate; my $f = $hi1 + ($hi0 - $hi1) * exp(-$t / ($len * .6)); my $k = 1 - exp(-$pi2 * $f / $rate);
    $a += ((rand(2) - 1) - $a) * $k; $b += ($a - $b) * $k; $h += ($b - $h) * (1 - exp(-$pi2 * $lo / $rate)); my $v = ($b - $h) * exp(-$t / $len) * $loud; $v *= $t / $attack if $attack && $t < $attack; $x->[$o + $i] += $v; } }
# A note that falls, for the punch in the chest
sub thump { my ($x, $at, $loud, $len, $f0, $f1, $drop) = @_; my $p = 0; my $o = int($at * $rate); for my $i (0 .. int($len * 6 * $rate)) { last if $o + $i >= @$x; my $t = $i / $rate; $p += $pi2 * ($f1 + ($f0 - $f1) * exp(-$t / $drop)) / $rate; $x->[$o + $i] += sin($p) * exp(-$t / $len) * $loud } }
sub ring { my ($x, $at, $loud, $len, @f) = @_; my $o = int($at * $rate); for my $i (0 .. int($len * 6 * $rate)) { last if $o + $i >= @$x; my $t = $i / $rate; my $v = 0; $v += sin($pi2 * $_ * $t) * exp(-$t / $len * (.6 + $_ / 4000)) for @f; $x->[$o + $i] += $v * $loud / @f } }
sub echo { my ($x, @e) = @_; my @y = @$x; for my $e (@e) { my ($d, $g, $k) = ($e->[0] * $rate, @$e[1, 2]); my $l = 0; for my $i (int($d) .. $#y) { $l += ($y[$i - $d] - $l) * $k; $x->[$i] += $l * $g } } }
sub finish { my ($x, $drive, $fade) = @_; my $peak = 0; for (@$x) { $peak = abs $_ if abs $_ > $peak } @$x = map { tanh($drive * $_ / $peak) } @$x; my $m = 0; $peak = 0; for (@$x) { $peak = abs $_ if abs $_ > $peak } my $n = @$x; my $f = int($fade * $rate);
  for my $i (0 .. $#$x) { my $v = $x->[$i] / $peak; $v *= ($n - $i) / $f if $n - $i < $f; $x->[$i] = int($v * 31000) } push @$x, 0 while @$x % 16; $x }
sub clack { my ($x, $at, $loud, $low, @f) = @_; noise($x, $at, $loud, .006, 9000, 3000, 900); ring($x, $at, $loud * .55, .018, @f); thump($x, $at, $loud * .5, .014, $low * 2, $low, .006) }

# The shots. A gun is loud because it stays at full volume for a tenth of a second or more, not because of its peak: a crack
# from the bullet, the bark of the blast (noise around a few low and middle tones), all squeezed as hard as it goes, and then
# the bang coming back from everything around.
sub band { my ($f, $q, $n) = @_; my $w = $pi2 * $f / $rate; my $al = sin($w) / (2 * $q); my $a0 = 1 + $al; my ($b0, $a1, $a2) = ($al / $a0, -2 * cos($w) / $a0, (1 - $al) / $a0); my ($x1, $x2, $y1, $y2, $e) = (0) x 5; my @o;
  for (1 .. $n + 400) { my $x = rand(2) - 1; my $y = $b0 * ($x - $x2) - $a1 * $y1 - $a2 * $y2; ($x2, $x1, $y2, $y1) = ($x1, $x, $y1, $y); next if $_ <= 400; $e += $y * $y; push @o, $y } $e = sqrt($e / $n); $_ /= $e for @o; \@o }
sub shot { my (%o) = @_; my $x = silence($o{len}); my $n = @$x;
  for my $b (@{ $o{bark} }) { my ($f, $q, $g, $d) = @$b; my $w = band($f, $q, $n); for my $i (0 .. $n - 1) { my $t = $i / $rate; my $e = $g * exp(-$t / $d); last if $e < .0005; $x->[$i] += $w->[$i] * $e * ($t < .0006 ? $t / .0006 : 1) } }
  # The turbulence of the gas makes it rough.
  { my $w = band(110, .7, $n); $x->[$_] *= 1 + .38 * tanh($w->[$_]) for 0 .. $n - 1 }
  noise($x, 0, $o{crack} * 2.2, $o{snap}, 14000, 7000, 1500);
  { my $l = int($o{wave} * $rate); $x->[$_] += $o{crack} * 1.6 * (1 - 2 * $_ / $l) for 0 .. $l } # The shock wave: up, down, and back
  thump($x, .0005, $o{punch}, $o{boom}, @{ $o{fall} });
  # Squeezed
  { my $e = 0; my ($up, $down) = (1 - exp(-1 / (.0002 * $rate)), 1 - exp(-1 / (.03 * $rate))); my $peak = 0; for (@$x) { $peak = abs $_ if abs $_ > $peak }
    for (@$x) { my $a = abs($_) / $peak; $e += ($a - $e) * ($a > $e ? $up : $down); my $g = ($e + .012) ** -$o{squeeze}; $_ = tanh($o{drive} * $_ / $peak * $g) } 
    # Without bringing up the very end of it
    for my $i (0 .. $n - 1) { my $t = $i / $rate - $o{hold}; $x->[$i] *= exp(-$t / $o{release}) if $t > 0 } }
  my @dry = @$x;
  for my $b (@{ $o{tail} }) { my ($f, $q, $g, $d) = @$b; my $w = band($f, $q, $n); for my $i (0 .. $n - 1) { my $t = $i / $rate; $x->[$i] += $w->[$i] * $g * exp(-$t / $d) * (1 - exp(-$t / .018)) } }
  for my $e (@{ $o{slap} }) { my ($at, $g, $cut) = @$e; my $k = 1 - exp(-$pi2 * $cut / $rate); my $l = 0; my $m = 0; for my $i (int($at * $rate) .. $n - 1) { $l += ($dry[$i - int($at * $rate)] - $l) * $k; $m += ($l - $m) * $k; $x->[$i] += $m * $g } }
  if ($o{clack}) { clack($x, @$_) for @{ $o{clack} } }
  my $f = int(.15 * $rate); for my $i (0 .. $n - 1) { my $v = tanh(1.25 * $x->[$i]) / tanh(1.25); $v = $v > 1 ? 1 : $v < -1 ? -1 : $v; $v *= ($n - $i) / $f if $n - $i < $f; $x->[$i] = int($v * 32000) } push @$x, 0 while @$x % 16; $x }

# The AK: short but very deep, chosen by ear from a few
$rate = 32000;
my $ak = shot(len => 1.1, crack => 2.4, snap => .006, wave => .0018, punch => 5, boom => .095, fall => [170, 46, .026], squeeze => .66, drive => 6, hold => .085, release => .055,
  bark => [[85, .9, 2.2, .11], [180, .9, 2.4, .10], [390, 1, 2, .078], [850, .9, 1.5, .055], [1900, .7, 1.1, .035], [4800, .6, .6, .014]],
  tail => [[130, .6, .20, .32], [400, .6, .16, .25], [1200, .6, .07, .14]], slap => [[.070, .24, 1900], [.120, .18, 1300], [.20, .13, 900]]);
$rate = 32000;
my $shotgun = shot(len => 1.25, crack => 2.4, snap => .011, wave => .0019, punch => 3.8, boom => .13, fall => [160, 41, .03], squeeze => .68, drive => 5.5, hold => .15, release => .09,
  bark => [[90, .9, 2, .14], [200, .9, 2, .13], [430, 1, 1.7, .10], [950, .9, 1.4, .075], [2100, .7, 1.1, .05], [5000, .6, .7, .022]],
  tail => [[140, .6, .20, .40], [420, .6, .17, .32], [1200, .6, .09, .18]], slap => [[.066, .26, 2200], [.113, .20, 1500], [.187, .16, 1000], [.296, .11, 700]]);
# The .50 revolver: the deepest and longest of them all, a crack and then a blast that rolls away
$rate = 32000;
my $revolver = shot(len => 1.45, crack => 3, snap => .012, wave => .0024, punch => 5.5, boom => .16, fall => [185, 36, .03], squeeze => .7, drive => 6.5, hold => .17, release => .11,
  bark => [[70, .9, 2.6, .17], [150, .9, 2.4, .15], [340, 1, 1.9, .11], [800, .9, 1.4, .07], [2000, .7, 1.1, .045], [5200, .6, .8, .02]],
  tail => [[110, .6, .26, .48], [360, .6, .19, .38], [1000, .6, .09, .2]], slap => [[.080, .28, 2000], [.140, .22, 1400], [.23, .18, 900], [.36, .13, 600]]);
# The grenade launcher: a hollow "thoomp" from a wide tube
$rate = 22050;
my $launcher = shot(len => .55, crack => .5, snap => .006, wave => .003, punch => 3.4, boom => .06, fall => [300, 82, .02], squeeze => .5, drive => 3, hold => .06, release => .05,
  bark => [[130, 2.5, 1.6, .07], [290, 5, 2.2, .075], [610, 5, 1.2, .05], [1400, 1, .5, .02], [3500, .7, .35, .012]],
  tail => [[200, .6, .10, .15], [700, .6, .06, .10]], slap => [[.07, .16, 1500], [.13, .10, 900]], clack => [[.11, .3, 200, 1300, 2300]]);
# What you feel in your chest, played below the shots
$rate = 11025;
sub boom { my ($len, $d, $f0, $f1, $drop) = @_; my $x = silence($len); thump($x, 0, 1, $d, $f0, $f1, $drop); my $w = band(95, .7, scalar @$x); $x->[$_] += .3 * $w->[$_] * exp(-$_ / $rate / $d) for 0 .. $#$x; finish($x, 3.2, $len * .4) }
boom(.36, .065, 170, 58, .02); my $big = boom(.8, .15, 140, 42, .035);
$rate = 22050;
# Handling the guns: short, dry and close, like in shooters from around 2000. Metal on metal is a few narrow bands of noise
# that die within a hundredth of a second, never a clean tone, and one "click" is always several tiny hits.
sub hit { my ($x, $at, $loud, $d, @f) = @_; my $o = int($at * $rate); for my $f (@f) { my ($hz, $g) = @$f; my $n = int($d * 7 * $rate); my $w = band($hz, 5, $n); my $l = $d * (1800 / ($hz + 900)) ** .5; for my $i (0 .. $n - 1) { last if $o + $i >= @$x; $x->[$o + $i] += $w->[$i] * $g * $loud * exp(-$i / $rate / $l) } }
  noise($x, $at, $loud * 1.6, .0012, 11000, 6000, 1500) }
sub metal { my ($x, $at, $loud, $size) = @_; my @f = map { [$_->[0] / $size, $_->[1]] } [620, .8], [1450, 1], [2700, .9], [4300, .55], [6100, .3]; hit($x, $at, $loud, .010, @f); hit($x, $at + .007 + rand(.004), $loud * .45, .006, @f); hit($x, $at + .019 + rand(.006), $loud * .2, .005, @f) }
sub scrape { my ($x, $at, $loud, $len, $hz) = @_; my $o = int($at * $rate); my $n = int($len * $rate); my ($a, $b) = (band($hz, 1.4, $n), band(70, .8, $n)); for my $i (0 .. $n - 1) { last if $o + $i >= @$x; my $t = $i / $n; $x->[$o + $i] += $a->[$i] * $loud * (.35 + .65 * abs($b->[$i])) * sin(3.1416 * $t ** .7) } }
sub dry { my ($x, $drive) = @_; finish($x, $drive, .03) }
# Chk-chk: back with a scrape and a stop, forward and locked
my $pump = silence(.46); metal($pump, .004, .5, 1.1); scrape($pump, .01, .42, .085, 2100); metal($pump, .095, 1.5, 1.25); scrape($pump, .20, .38, .075, 2500); metal($pump, .272, 1.9, 1.4); dry($pump, 2.6);
# The magazine: the catch and a slide out, then in with a clunk and a slap
my $away = silence(.27); metal($away, .003, .9, .75); scrape($away, .02, .5, .10, 1700); metal($away, .118, 1, 1.2); dry($away, 2.3);
my $in = silence(.30); scrape($in, 0, .4, .07, 1500); metal($in, .072, 1.2, 1.35); metal($in, .150, 1.9, 1.05); hit($in, .150, .9, .02, [230, 1], [410, .8]); dry($in, 2.5);
# One shell or grenade pushed in, past the spring
my $shell = silence(.19); scrape($shell, 0, .4, .05, 2600); metal($shell, .048, 1.3, .95); metal($shell, .088, .7, .7); dry($shell, 2.2);
my $load = silence(.26); scrape($load, 0, .4, .07, 1100); metal($load, .072, 1.5, 1.7); hit($load, .072, 1, .022, [190, 1], [370, .7]); metal($load, .150, .8, .8); dry($load, 2.3);
# The bolt: pulled all the way back, and let go
my $bolt = silence(.40); metal($bolt, .003, .5, .9); scrape($bolt, .01, .45, .07, 2300); metal($bolt, .082, 1.4, 1.05); scrape($bolt, .205, .4, .035, 2900); metal($bolt, .240, 2.1, 1.2); dry($bolt, 2.7);
# The trigger of an empty gun
my $dry = silence(.08); metal($dry, .002, 1, .62); dry($dry, 1.8);
# A grenade hitting the ground: a hollow, heavy piece of metal, "tonk", with a short rattle after it. The tones don't fit
# together, so that it's a clunk and not a bell.
my $bounce = silence(.30);
hit($bounce, .002, 1.3, .030, [240, 1], [410, 1.2], [690, 1.1]); hit($bounce, .002, 1.1, .016, [1130, 1], [1870, .9], [2950, .6]);
ring($bounce, .002, 2.6, .042, 412, 688, 1127, 1864); metal($bounce, .058, .35, 1.2); metal($bounce, .101, .16, 1); dry($bounce, 3);
# The flamethrower: a rushing roar that comes up and fades again. One starts before the last one ends, so it never stops.
$rate = 16000;
my $flame = silence(1.35); { my $n = @$flame; my @b = ([60, .8, 1.5], [140, .8, 1.5], [320, .7, 1.1], [800, .6, .62], [2100, .5, .42], [4600, .5, .22]);
  my $slow = band(7, .6, $n); my $fast = band(23, .7, $n);
  for my $b (@b) { my $w = band($b->[0], $b->[1], $n); for my $i (0 .. $n - 1) { my $t = $i / $rate; my $up = $t < .3 ? sin($t / .3 * 1.5708) : $t > 1.0 ? cos(($t - 1.0) / .35 * 1.5708) : 1; $flame->[$i] += $w->[$i] * $b->[2] * $up * (1 + .16 * $slow->[$i] + .2 * tanh($fast->[$i])) } } finish($flame, 1.5, .02) }
# And how it starts: a click, a hiss and a "whoomp"
my $whoomp = silence(.55); noise($whoomp, 0, .5, .05, 7000, 5000, 2500); noise($whoomp, .05, 2.4, .11, 1500, 260, 60, .03); thump($whoomp, .05, 1.6, .10, 150, 52, .05); noise($whoomp, .06, .5, .12, 5000, 2000, 900, .02); finish($whoomp, 2, .1);
$rate = 22050;
# The voice of the Gutsprout: a throat full of slime. A rough buzz and breath go through three resonances that jump around,
# like something wet that opens and closes. Short, so that it can make a lot of them. It's all made here, like everything else.
sub smooth { my ($n, $hz) = @_; my $l = $rate / $hz; my ($a, $b) = (rand(2) - 1, rand(2) - 1); my $at = 0; my @y; for (0 .. $n - 1) { if ($at >= $l) { $at -= $l; ($a, $b) = ($b, rand(2) - 1) } my $k = $at / $l; $k = $k * $k * (3 - 2 * $k); push @y, $a + ($b - $a) * $k; $at++ } \@y }
sub throat { my (%o) = @_; my $x = silence($o{len}); my $n = @$x; my ($j, $w, $r) = (smooth($n, 35), smooth($n, $o{wet}), smooth($n, $o{rough})); my $ph = 0; my @s = map { [0, 0] } @{ $o{mouth} };
  for my $i (0 .. $n - 1) { my $t = $i / $n; my $f = $o{f0}->($t) * (1 + $o{shake} * $j->[$i]); $ph += $f / $rate; $ph -= int $ph; my $buzz = $ph < .3 ? 1 - $ph / .15 : -1 + ($ph - .3) * .6;
    my $in = $buzz * (1 - $o{breath}) + (rand(2) - 1) * $o{breath} * ($ph < .5 ? 1.5 : .5); $in *= 1 + .8 * tanh(3 * $r->[$i]); my $out = 0; my $k = 0;
    for my $m (@{ $o{mouth} }) { my ($hz, $g, $damp) = @$m; my $c = 2 * sin(3.14159 * $hz * (1 + $o{gape} * $w->[$i]) * (.75 + .5 * $o{open}->($t)) / $rate); my $s = $s[$k++]; $s->[0] += $c * $s->[1]; my $h = $in - $s->[0] - $damp * $s->[1]; $s->[1] += $c * $h; $out += $s->[1] * $g }
    $x->[$i] = $out * $o{loud}->($t) } $x }
sub hump { my ($t, $up, $down) = @_; $t < $up ? $t / $up : $t > $down ? (1 - $t) / (1 - $down) : 1 }
sub squish { my ($x, $at, $loud, $len, $hz) = @_; my $o = int($at * $rate); my $n = int($len * $rate); my $v = smooth($n, 60); my ($a, $b) = (0, 0); for my $i (0 .. $n - 1) { last if $o + $i >= @$x; my $t = $i / $n; my $c = 2 * sin(3.14159 * $hz * (1 + .6 * $v->[$i]) * (1.5 - $t) / $rate); $a += $c * $b; my $h = (rand(2) - 1) - $a - .35 * $b; $b += $c * $h; $x->[$o + $i] += $b * $loud * hump($t, .08, .35) } }
$rate = 16000;
my $shriek = throat(len => .68, f0 => sub { my $t = $_[0]; 210 + 330 * sin(3.14159 * $t ** .6) + ($t < .15 ? 0 : 60 * sin(75 * $t)) }, shake => .16, breath => .5, rough => 70, wet => 22, gape => .3, open => sub { hump($_[0], .2, .7) }, loud => sub { hump($_[0], .04, .75) }, mouth => [[620, 1, .3], [1500, 1.1, .22], [3100, .9, .25]]); finish($shriek, 4, .03);
my $snarl = throat(len => .46, f0 => sub { 62 + 40 * (1 - $_[0]) }, shake => .3, breath => .55, rough => 48, wet => 30, gape => .45, open => sub { hump($_[0], .35, .6) }, loud => sub { hump($_[0], .06, .55) }, mouth => [[380, 1.2, .3], [980, 1, .3], [2600, .8, .3]]); finish($snarl, 4.5, .03);
my $chitter = silence(.42); { my $at = .005; while ($at < .36) { my $c = throat(len => .045, f0 => sub { 130 + 90 * $_[0] }, shake => .3, breath => .6, rough => 90, wet => 40, gape => .3, open => sub { $_[0] }, loud => sub { (1 - $_[0]) ** 1.5 }, mouth => [[900 + rand 500, 1, .2], [2200 + rand 900, 1.2, .18]]); my $o = int($at * $rate); my $g = .5 + rand .6; $o + $_ < @$chitter and $chitter->[$o + $_] += $g * $c->[$_] for 0 .. $#$c; $at += .022 + rand .034 } } finish($chitter, 3, .03);
my $chomp = silence(.34); thump($chomp, 0, 1.6, .035, 190, 62, .02); noise($chomp, 0, 1.7, .012, 7000, 3000, 900); noise($chomp, .024, 1.2, .016, 5200, 2000, 700); squish($chomp, .02, 1.3, .17, 900); noise($chomp, .11, .8, .01, 6000, 3000, 1200); squish($chomp, .13, .9, .18, 520); finish($chomp, 3, .04);
my $munch = silence(.62); for my $at (0, .13, .29, .42) { noise($munch, $at, .7 + rand .5, .012, 6000, 2500, 900); squish($munch, $at + .01, 1 + rand .5, .13, 600 + rand 700); thump($munch, $at, .6, .02, 140, 70, .02) } finish($munch, 2.5, .05);
my $tear = silence(.6); { my $n = @$tear; my $w = band(2300, .7, $n); my $at = 0; while ($at < .3) { my $o = int($at * $rate); my $l = .008 + rand .012; $tear->[$_] += $w->[$_] * 2.4 * exp(-($_ - $o) / $rate / $l) for $o .. ($o + int(.05 * $rate)); $at += .006 + rand(.03) * (1 - $at * 2.5) } } squish($tear, .12, 1.6, .22, 700); squish($tear, .26, 1.8, .3, 420); thump($tear, .28, 1.8, .05, 130, 50, .03); finish($tear, 3, .05);
# A claw on stone: hard and dry, with a bit of wood below it
my $tap = silence(.07); clack($tap, 0, 1.4, 210, 1750, 2900, 4300); noise($tap, .0012, 1.1, .0035, 8000, 5200, 2400); clack($tap, .011, .35, 330, 2300, 3700); finish($tap, 2.6, .02);
my @all = (['Ak', $ak, 32000], ['Launcher', $launcher, 22050], ['Shotgun', $shotgun, 32000], ['Revolver', $revolver, 32000], ['Pump', $pump], ['MagOut', $away], ['MagIn', $in], ['Shell', $shell], ['Load', $load], ['Bolt', $bolt], ['Dry', $dry], ['Bounce', $bounce], ['BigBoom', $big, 11025], ['Flame', $flame, 16000], ['Whoomp', $whoomp, 16000], ['Shriek', $shriek, 16000], ['Snarl', $snarl, 16000], ['Chitter', $chitter, 16000], ['Chomp', $chomp, 16000], ['Munch', $munch, 16000], ['Tear', $tear, 16000], ['Tap', $tap, 16000], ['Cannon', [@$launcher], 22050]);
# The launcher itself uses a recording: 16 bits, one channel, 22050 Hz. What is made above is for the cannons of the army.
if (open my $h, '<:raw', "$Bin/../../sounds/grenade_launcher.wav") { local $/; my $d = <$h>; my $at = index($d, 'data'); my $x = [map { $_ * .84 } unpack 's<*', substr($d, $at + 8, unpack('V', substr($d, $at + 4, 4)))]; push @$x, 0 while @$x % 16; $all[1][1] = $x } else { die "sounds/grenade_launcher.wav is missing\n" }

# The game's mixer makes everything a bit duller, because it guesses what is between two samples from only four of them. So the
# high notes are made louder here by as much as it takes away. At 32000 Hz it's always the same four numbers; at other rates
# it's the average. And a sound fades in during the first 184 samples, so there is some silence for that.
sub kernel { my $x = abs $_[0]; my ($B, $C) = (.6, .2); $x < 1 ? ((12 - 9 * $B - 6 * $C) * $x ** 3 + (-18 + 12 * $B + 6 * $C) * $x ** 2 + 6 - 2 * $B) / 6 : $x < 2 ? ((-$B - 6 * $C) * $x ** 3 + (6 * $B + 30 * $C) * $x ** 2 + (-12 * $B - 48 * $C) * $x + 8 * $B + 24 * $C) / 6 : 0 }
my %mixer; sub mixer { my ($r) = @_; $mixer{$r} ||= $r == 32000 ? [[-1, 0x0C39 / 32779], [0, 0x66AD / 32779], [1, 0x0D46 / 32779], [2, -0x21 / 32779]] : do { my @k; my $sum = 0;
  for my $t (-5 .. 5) { my $v = 0; for my $j (0 .. 63) { my $w = ($j + .5) / 64 * 3.14159265; my $k = 0; $k += kernel(($_ + .5) / 32) * cos($w * ($_ + .5) / 32) / 16 for 0 .. 63; $v += $k * cos($w * $t) / 64 } push @k, [$t, $v]; $sum += $v } $_->[1] /= $sum for @k; \@k } }
sub mixed { my ($x, $r) = @_; my $n = @$x; my @y = (0) x $n; for my $k (@{ mixer($r) }) { my ($t, $g) = @$k; for my $i (($t < 0 ? -$t : 0) .. $n - 1 - ($t > 0 ? $t : 0)) { $y[$i] += $x->[$i + $t] * $g } } \@y }
sub brighter { my ($x, $r) = @_; my @y = @$x; for (1 .. 9) { my $m = mixed(\@y, $r); $y[$_] += $x->[$_] - $m->[$_] for 0 .. $#y } my $over = 0; for (@y) { $_ = int($_ + ($_ < 0 ? -.5 : .5)); if (abs $_ > 32767) { $over++; $_ = $_ < 0 ? -32767 : 32767 } } (\@y, $over) }

# Four predictors: each new sample is guessed from the last two.
my @coef = ([0, 0], [.94, 0], [1.72, -.76], [1.92, -.935]);
my @book;
for my $c (@coef) { my @rows;
  for my $s ([1, 0], [0, 1]) { my ($a, $b) = @$s; my @r;
    for (1 .. 8) { my $v = $c->[0] * $b + $c->[1] * $a; push @r, int($v * 2048 + ($v < 0 ? -.5 : .5)); ($a, $b) = ($b, $v) }
    push @rows, \@r; }
  push @book, \@rows; }
sub encode { my ($name, @x) = @_; my $n = @x;
my @data; my @dec; my ($p2, $p1) = (0, 0);
for (my $f = 0; $f < $n; $f += 16) { my $best;
  for my $p (0 .. 3) { my ($r1, $r2) = @{ $book[$p] };
    for my $scale (0 .. 12) { my ($a, $b) = ($p2, $p1); my (@nib, @o); my $err = 0;
      for my $v (0, 8) { my @ix;
        for my $i (0 .. 7) {
          my $acc = $r1->[$i] * $a + $r2->[$i] * $b; $acc += $r2->[$i - 1 - $_] * $ix[$_] for 0 .. $i - 1;
          my $q = ($x[$f + $v + $i] - $acc / 2048) / (1 << $scale); $q = int($q + ($q < 0 ? -.5 : .5));
          $q = -8 if $q < -8; $q = 7 if $q > 7; push @nib, $q & 15; $ix[$i] = $q * (1 << $scale);
          my $s = POSIX_floor(($acc + $ix[$i] * 2048) / 2048); $s = -32768 if $s < -32768; $s = 32767 if $s > 32767;
          push @o, $s; $err += ($s - $x[$f + $v + $i]) ** 2; }
        ($a, $b) = @o[-2, -1]; last if $best && $err >= $best->[0]; }
      next if @o < 16; $best = [$err, $p, $scale, \@nib, \@o] if !$best || $err < $best->[0]; } }
  my (undef, $p, $scale, $nib, $o) = @$best; push @data, ($scale << 4) | $p;
  push @data, ($nib->[$_ * 2] << 4) | $nib->[$_ * 2 + 1] for 0 .. 7;
  push @dec, @$o; ($p2, $p1) = @$o[14, 15]; }
sub POSIX_floor { my $i = int($_[0]); $i > $_[0] ? $i - 1 : $i }
my ($sig, $noise) = (0, 0); for (0 .. $n - 1) { $sig += $x[$_] ** 2; $noise += ($x[$_] - $dec[$_]) ** 2 }
printf "$name: samples %d, bytes %d, signal to noise %.1f dB\n", $n, scalar @data, 10 * log($sig / $noise) / log(10);
return (\@data, \@dec); }
sub table { my ($per, @v) = @_; my $s = ''; while (@v) { $s .= '    ' . join(', ', splice(@v, 0, $per)) . ",\n" } $s }
sub wav { my ($f, $r, @x) = @_; open my $h, '>:raw', $f or die; my $d = pack('s<*', @x); print $h 'RIFF', pack('V', 36 + length $d), 'WAVEfmt ', pack('VvvVVvv', 16, 1, 1, $r, $r * 2, 2, 16), 'data', pack('V', length $d), $d }
open my $h, '>:raw', $out or die; print $h "// Made by tools/make_gun_sounds.pl\n#include \"gun_sound.h\"\n\n"; my @t;
for my $e (@all) { my ($name, $x, $r) = @$e; $rate = $r || 22050; my $lead = $rate == 32000 ? 192 : 144; unshift @$x, (0) x $lead; my ($bright, $over) = brighter($x, $rate); print "   $name: $over samples too loud\n" if $over; my ($data, $dec) = encode($name, @$bright); printf $h "static const u8 s%sData[%d] = {\n%s};\n\n", $name, scalar @$data, table(18, map { sprintf '0x%02X', $_ } @$data); push @t, sprintf("    { s%sData, %d, %.1ff },\n", $name, scalar @$x, $rate);
  my $rms = 0; my $q = int(.1 * $rate); $rms += $dec->[$_] ** 2 / $q for map { $lead + $_ } 0 .. ($q < @$dec - $lead ? $q : @$dec - $lead) - 1; printf "   %s loudness in the first 0.1 s: %.0f%% of the maximum\n", $name, sqrt($rms) / 327.67; if ($raw) { my $m = mixed($dec, $rate); my @s = map { $_ > 32767 ? 32767 : $_ < -32768 ? -32768 : int $_ } @$m; wav("$raw/" . lc($name) . '.wav', $rate, @s[$lead .. $#s]) } }
print $h "// In the order of GunSoundId\nconst GunSoundData gGunSounds[] = {\n", @t, "};\n"; close $h;
