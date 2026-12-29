#!/usr/bin/perl
# Makes the sound of a flying helicopter, in the game's own compressed format (see make_engine_sound.pl, which has the same
# predictors). It loops without a seam: everything in it repeats a whole number of times.
# Usage: make_rotor_sound.pl <output .c> [<.wav file>]
use strict; use warnings;
my ($out, $wav) = @ARGV; srand(23);
my $rate = 16000; my $n = 16000; my $beats = 12; my $pi2 = 6.2831853; # One second, in which twelve blades go past
my @x = (0) x $n;
sub tanh { my $e = exp(2 * $_[0]); ($e - 1) / ($e + 1) }
# Noise around a frequency, that also goes on from the end to the start
sub band { my ($f, $q) = @_; my @in = map { rand(2) - 1 } 1 .. $n; my $w = $pi2 * $f / $rate; my $al = sin($w) / (2 * $q); my $a0 = 1 + $al;
  my ($b0, $a1, $a2) = ($al / $a0, -2 * cos($w) / $a0, (1 - $al) / $a0); my ($x1, $x2, $y1, $y2) = (0) x 4; my @o = (0) x $n; my $e = 0;
  for my $i (0 .. 2 * $n - 1) { my $v = $in[$i % $n]; my $y = $b0 * ($v - $x2) - $a1 * $y1 - $a2 * $y2; ($x2, $x1, $y2, $y1) = ($x1, $v, $y1, $y); $o[$i % $n] = $y if $i >= $n }
  $e += $_ ** 2 for @o; $e = sqrt($e / $n); [map { $_ / $e } @o] }
my @slap = ([95, .8, .9, .040], [210, .9, 1.05, .034], [430, .9, .75, .024], [950, .8, .36, .013], [2200, .7, .12, .006]); # Frequency, width, loudness, length
my @noise = map { band($_->[0], $_->[1]) } @slap;
my ($air, $rush) = (band(620, .5), band(1500, .7));
for my $b (0 .. $beats - 1) {
  my $at = $b * $n / $beats; my $loud = ($b % 2 ? .88 : 1) * (.95 + rand(.1)); # One of the two blades is always a bit louder.
  # First the blade rushes closer, then it slaps through the air that the last one left behind.
  for my $i (-900 .. -1) { my $t = 1 + $i / 900; $x[($at + $i) % $n] += $rush->[($at + $i) % $n] * $t ** 3 * .22 * $loud }
  my $p = 0;
  for my $i (0 .. 4200) { my $t = $i / $rate; my $j = ($at + $i) % $n; my $v = 0; my $up = $i < 24 ? $i / 24 : 1;
    $v += $noise[$_][$j] * $slap[$_][2] * exp(-$t / $slap[$_][3]) for 0 .. $#slap;
    $p += $pi2 * (62 + 70 * exp(-$t / .02)) / $rate; $v += 1.9 * sin($p) * exp(-$t / .038); # What you feel in your chest
    $x[$j] += $v * $up * $loud; } }
for my $i (0 .. $n - 1) { my $t = $i / $rate; my $swing = .5 + .5 * cos($pi2 * $beats * $t);
  $x[$i] += $air->[$i] * (.05 + .10 * $swing);
  $x[$i] += .085 * sin($pi2 * 66 * $_ * $t + $_) / $_ ** .6 for 1 .. 9; # The tail rotor
  # And the turbine: a few high notes that swell a little
  $x[$i] += .045 * (1 + .3 * sin($pi2 * 3 * $t)) * sin($pi2 * 1730 * $t) + .03 * (1 + .3 * sin($pi2 * 2 * $t + 1)) * sin($pi2 * 2595 * $t) + .02 * sin($pi2 * 3460 * $t); }
my $rms = 0; $rms += $_ ** 2 / $n for @x; $rms = sqrt($rms); @x = map { tanh(.62 * $_ / $rms) } @x;
{ my $l = 0; for (@x, @x) { $l += ($_ - $l) * .72; $_ = $l } } # Not too sharp
my $mean = 0; $mean += $_ / $n for @x; my $peak = 0; for (@x) { $_ -= $mean; $peak = abs $_ if abs $_ > $peak } @x = map { int($_ * 30000 / $peak) } @x;

my @coef = ([0, 0], [.94, 0], [1.72, -.76], [1.92, -.935]); my @book;
for my $c (@coef) { my @rows;
  for my $s ([1, 0], [0, 1]) { my ($a, $b) = @$s; my @r;
    for (1 .. 8) { my $v = $c->[0] * $b + $c->[1] * $a; push @r, int($v * 2048 + ($v < 0 ? -.5 : .5)); ($a, $b) = ($b, $v) }
    push @rows, \@r; }
  push @book, \@rows; }
sub fl { my $i = int($_[0]); $i > $_[0] ? $i - 1 : $i }
my (@data, @dec); my ($p2, $p1) = (0, 0);
for (my $f = 0; $f < $n; $f += 16) { my $best;
  for my $p (0 .. 3) { my ($r1, $r2) = @{ $book[$p] };
    for my $scale (0 .. 12) { my ($a, $b) = ($p2, $p1); my (@nib, @o); my $err = 0;
      for my $v (0, 8) { my @ix;
        for my $i (0 .. 7) {
          my $acc = $r1->[$i] * $a + $r2->[$i] * $b; $acc += $r2->[$i - 1 - $_] * $ix[$_] for 0 .. $i - 1;
          my $q = ($x[$f + $v + $i] - $acc / 2048) / (1 << $scale); $q = int($q + ($q < 0 ? -.5 : .5));
          $q = -8 if $q < -8; $q = 7 if $q > 7; push @nib, $q & 15; $ix[$i] = $q * (1 << $scale);
          my $s = fl(($acc + $ix[$i] * 2048) / 2048); $s = -32768 if $s < -32768; $s = 32767 if $s > 32767;
          push @o, $s; $err += ($s - $x[$f + $v + $i]) ** 2; }
        ($a, $b) = @o[-2, -1]; last if $best && $err >= $best->[0]; }
      next if @o < 16; $best = [$err, $p, $scale, \@nib, \@o] if !$best || $err < $best->[0]; } }
  my (undef, $p, $scale, $nib, $o) = @$best; push @data, ($scale << 4) | $p;
  push @data, ($nib->[$_ * 2] << 4) | $nib->[$_ * 2 + 1] for 0 .. 7;
  push @dec, @$o; ($p2, $p1) = @$o[14, 15]; }
my ($sig, $noi) = (0, 0); for (0 .. $n - 1) { $sig += $x[$_] ** 2; $noi += ($x[$_] - $dec[$_]) ** 2 }
printf "samples %d, bytes %d, signal to noise %.1f dB, loop step %d (biggest step %d)\n", $n, scalar @data, 10 * log($sig / $noi) / log(10),
  abs($dec[0] - $dec[-1]), (sort { $b <=> $a } map { abs($dec[$_] - $dec[$_ - 1]) } 1 .. $n - 1)[0];
sub table { my ($per, @v) = @_; my $s = ''; while (@v) { $s .= '    ' . join(', ', splice(@v, 0, $per)) . ",\n" } $s }
open my $h, '>', $out or die; binmode $h;
print $h "// Made by tools/make_rotor_sound.pl\n#include \"gun_sound.h\"\n\n";
printf $h "static const u8 sRotorData[%d] = {\n%s};\n\n", scalar @data, table(18, map { sprintf '0x%02X', $_ } @data);
printf $h "static const s16 sRotorLoop[16] = {\n%s};\n\n", table(8, @dec[0 .. 15]);
printf $h "const GunSoundData gRotorSound = { sRotorData, %d, %.1ff, sRotorLoop };\n", $n, $rate; close $h;
if ($wav) { my @w = (@dec) x 4; # The way it sounds while one flies over
  @w = map { my $t = $_ / $rate; my $d = sqrt(1 + (($t - 2) * 1.5) ** 2); int($w[$_] / $d) } 0 .. $#w; my $d = pack 's<*', @w;
  open my $r, '>', $wav or die; binmode $r; print $r 'RIFF', pack('V', 36 + length $d), 'WAVEfmt ', pack('VvvVVvv', 16, 1, 1, $rate, $rate * 2, 2, 16), 'data', pack('V', length $d), $d; close $r }
# How it's spread, to check it without ears
{ my %e; for my $r ([20, 90], [90, 180], [180, 400], [400, 900], [900, 2000], [2000, 5000]) { my ($a, $b) = @$r; my $s = 0; my $st = int(($b - $a) / 24) || 1; my $c = 0;
  for (my $f = $a; $f < $b; $f += $st) { my ($re, $im) = (0, 0); for my $i (0 .. $n / 2 - 1) { my $w = $pi2 * $f * $i / $rate; $re += $dec[$i] * cos $w; $im += $dec[$i] * sin $w } $s += ($re ** 2 + $im ** 2); $c++ } printf "%d-%d Hz: %.1f dB\n", $a, $b, 10 * log($s / $c * ($b - $a)) / log(10) }
  my @env; for my $k (0 .. 39) { my $s = 0; $s += $dec[$k * 100 + $_] ** 2 for 0 .. 99; push @env, int(sqrt($s / 100) / 100) } print "loudness every 6 ms: @env\n"; }
