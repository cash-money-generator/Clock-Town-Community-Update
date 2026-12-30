#!/usr/bin/perl
# Makes the engine sounds, in the game's own compressed format: a small single-cylinder engine with an open exhaust for
# the bike, and a V12 for the car.
# Usage: make_engine_sound.pl <output .c> [<folder for the decoded samples, 16 bit>]
use strict; use warnings;
my ($out, $raw) = @ARGV;
srand(125);
my $rate = 16000; my $cycle = 640; my $cycles = 12; my $n = $cycle * $cycles; # 25 bangs per second at normal speed
my @x = (0) x $n;
# Frequency, how long it rings, loudness
my @rings = ([62, .022, 1.0], [118, .014, .95], [205, .010, .65], [390, .006, .42], [900, .003, .22]);
sub bang { my ($at, $loud, $dull) = @_; my $low = 0;
  for my $i (0 .. $cycle * 3) { my $t = $i / $rate; my $v = 0;
    $v += $_->[2] * sin(6.28318 * $_->[0] * $t) * exp(-$t / $_->[1]) for @rings;
    $low += ((rand(2) - 1) - $low) * .35;
    $v += $low * .55 * exp(-$t / .009) unless $dull;
    $x[($at + $i) % $n] += $v * $loud * ($i < 12 ? $i / 12 : 1); } }
for my $c (0 .. $cycles - 1) {
  bang($c * $cycle + int(rand(13)), .94 + rand(.12), 0);
  bang($c * $cycle + 330, .13, 1); } # The valves and the intake
my $mean = 0; $mean += $_ / $n for @x;
sub tanh { my $e = exp(2 * $_[0]); ($e - 1) / ($e + 1) }
@x = map { tanh(2.8 * ($_ - $mean)) } @x;
$mean = 0; $mean += $_ / $n for @x; $_ -= $mean for @x;
my $peak = 0; for (@x) { $peak = abs($_) if abs($_) > $peak }
@x = map { int($_ * 29000 / $peak) } @x;
my @grom = @x;

# A V12 at 4200 turns a minute. One cycle is two turns, in which every cylinder fires once, so the 12th harmonic is
# the bangs of all of them. Each row of six has its own exhaust, which makes the 6th the note you hear. The rest is the small differences between the
# cylinders, which make it growl.
my $cycle2 = 688; my $n2 = $cycle2 * 12; my @y = (0) x $n2; # 24000 samples per second
for my $k (1 .. 132) {
  my $level = $k == 3 ? .6 : $k == 6 ? 1.1 : $k % 6 == 0 ? .75 : $k % 3 == 0 ? .4 : .07 + rand(.07);
  $level *= 1 / ((1 + ($k / 16) ** 1.7) * (1 + ($k / 75) ** 3));
  # Neighbours in between that make it swell and beat a little from cycle to cycle
  for my $side ([0, 1], [-1 - int(rand(3)), .10], [1 + int(rand(3)), .10]) {
    my ($w, $phase) = (6.2831853 * ($k * 12 + $side->[0]) / $n2, rand(6.2831853)); my $a = $level * $side->[1];
    $y[$_] += $a * sin($w * $_ + $phase) for 0 .. $n2 - 1; } }
{ # Air rushing in with every bang
  my @noise = map { rand(2) - 1 } 1 .. $n2; my ($l, $h) = (0, 0);
  for my $i (0 .. $n2 * 2 - 1) { my $j = $i % $n2; $l += ($noise[$j] - $l) * .5; $h += ($l - $h) * .08;
    $y[$j] += ($l - $h) * .35 * (.6 + .4 * sin(6.2831853 * 12 * $j / $cycle2)) if $i >= $n2; } }
my $rms = 0; $rms += $_ ** 2 / $n2 for @y; $rms = sqrt($rms);
@y = map { my $v = $_ / $rms * .8; tanh($v + .3) } @y; # Loud pipes
$mean = 0; $mean += $_ / $n2 for @y; $_ -= $mean for @y;
$peak = 0; for (@y) { $peak = abs($_) if abs($_) > $peak }
@y = map { int($_ * 29000 / $peak) } @y;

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
printf "$name: samples %d, bytes %d, signal to noise %.1f dB, loop step %d (biggest step %d)\n", $n, scalar @data, 10 * log($sig / $noise) / log(10),
  abs($dec[0] - $dec[-1]), (sort { $b <=> $a } map { abs($dec[$_] - $dec[$_ - 1]) } 1 .. $n - 1)[0];
return (\@data, \@dec); }
sub table { my ($per, @v) = @_; my $s = ''; while (@v) { $s .= '    ' . join(', ', splice(@v, 0, $per)) . ",\n" } $s }
open my $h, '>', $out or die; binmode $h;
print $h "// Made by tools/make_engine_sound.pl\n#include \"vehicle_sound.h\"\n\n";
for my $e (['Grom', @grom], ['Car', @y]) { my ($name, @in) = @$e; my ($data, $dec) = encode($name, @in);
  printf $h "static const u8 s%sData[%d] = {\n%s};\n\n", $name, scalar @$data, table(18, map { sprintf '0x%02X', $_ } @$data);
  printf $h "static const s16 s%sLoop[16] = {\n%s};\n\n", $name, table(8, @$dec[0 .. 15]);
  if ($raw) { open my $r, '>', "$raw/" . lc($name) . '.raw' or die; binmode $r; print $r pack('s<*', @$dec); close $r } }
print $h "const s16 gEngineSoundBook[ENGINE_SOUND_PREDICTORS * 16] = {\n", table(8, map { (@{ $_->[0] }, @{ $_->[1] }) } @book), "};\n\n";
print $h "// The car and the bike\nconst EngineSoundData gEngineSounds[2] = {\n";
printf $h "    { s%sData, s%sLoop, %d, %.1ff },\n", @$_ for ['Car', 'Car', scalar @y, 24000], ['Grom', 'Grom', scalar @grom, 16000];
print $h "};\n"; close $h;
