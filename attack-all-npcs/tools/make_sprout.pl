# Makes the Gutsprout, the plant that grows out of whoever eats a magic bean: make_sprout.pl <out.c> [preview.png]
# 10 units are 1 unit in the game. The front of the body is +Z, and everything else grows along +Z from its joint.
use strict; use warnings; use FindBin; use lib $FindBin::Bin; require 'model_kit.pl'; our (%P, %M, %X, $part, $BEND, @T); %P = %M = %X = ();
my ($out, $png) = @ARGV; srand(7); my $no = {}; my $pi = 3.14159265;
# Textures: the sky, bark with long cracks, leaf veins, and wet flesh
$X{env} = [16, 16, [map { my $y = int($_ / 16); my $v = $y < 7 ? 235 - $y * 16 : $y < 9 ? 90 : 50 - $y * 2; $v < 0 ? 0 : $v } 0 .. 255]];
{ my @c = map { 150 + rand(90) } 0 .. 31; my @p; for my $y (0 .. 31) { for my $x (0 .. 31) { my $s = $c[($x + int(1.6 * sin($y * $pi / 8))) % 32]; my $v = $s + rand(34) - 17; $v *= .62 if (($x * 7 + int($y / 6) * 11) % 32) < 3; push @p, int($v > 255 ? 255 : $v) } } $X{bark} = [32, 32, \@p] }
{ my @p; for my $y (0 .. 31) { for my $x (0 .. 31) { my $d = abs($x - 15.5); my $v = 205 - $d * 3 + rand(18); $v = 255 if $d < 1; $v = 245 if $d >= 1 && (($y + int($d * .8)) % 8) == 0; push @p, int($v > 255 ? 255 : $v) } } $X{leaf} = [32, 32, \@p] }
{ my @p; for my $y (0 .. 31) { for my $x (0 .. 31) { my $v = 190 + 45 * sin($x * $pi / 4 + 1.5 * sin($y * $pi / 8)) + rand(26) - 13; push @p, int($v > 255 ? 255 : $v) } } $X{flesh} = [32, 32, \@p] }
%M = (bark => [[136,164,92],0,'bark',150], bark2 => [[116,126,84],0,'bark',110], belly => [[220,202,124],0,"bark",150], petal => [[156,64,150],0,'flesh',130], petal2 => [[120,152,80],0,'bark',120],
 flesh => [[226,84,104],0,'flesh',80], throat => [[96,16,30],70], tooth => [[238,226,178],70], thorn => [[214,190,120],50], leaf => [[96,168,58],0,'leaf',0], leaf2 => [[140,176,60],0,'leaf',0], eye => [[255,214,60],0], pupil => [[60,20,0],0], bean => [[120,72,34],110], sprig => [[110,190,60],60]);
sub cone { my ($m, $n, $r, $a, $b, $side) = @_; # From a to b
    my $d = norm(vsub($b, $a)); my $u = norm(cross($d, abs($d->[1]) > .9 ? [1,0,0] : [0,1,0])); my $v = cross($d, $u);
    my @r = map { my $t = 2 * $pi * $_ / $n; vadd($a, vadd(vmul($u, cos($t) * $r), vmul($v, sin($t) * $r))) } 0 .. $n - 1;
    T($r[$_], $r[($_ + 1) % $n], $b, $m) for 0 .. $n - 1; done(60, vadd($a, vmul(vsub($b, $a), .3))) }
sub leaf { my ($m, $len, $w, $curl, $at, $dir, $up) = @_; # A blade with a fold in the middle
    my $f = norm($dir); my $s = norm(cross($up, $f)); my $u = cross($f, $s); my @k = ([0,.12],[.2,.75],[.45,1],[.75,.66],[1,0]); my @r;
    for my $q (@k) { my ($z, $y) = ($q->[0] * $len, -$curl * $q->[0] ** 2 * $len); my $c = vadd($at, vadd(vmul($f, $z), vmul($u, $y))); push @r, [map { vadd($c, vadd(vmul($s, $_ * $q->[1] * $w), vmul($u, abs($_) * $q->[1] * $w * .35))) } -1, 0, 1] }
    skin($m, 0, @r); for my $t (@T) { if (dot($t->[3], $u) < 0) { @$t[1,2] = @$t[2,1]; $t->[3] = vmul($t->[3], -1) } } done(60, undef) }

# The body is a knobbly seed, bent forwards, with a pale belly.
$part = 'body_sprout';
my $lean = sub { my ($p) = @_; my ($x, $y, $z) = @$p; my $a = atan2($x, $z); my $k = 1 + .07 * cos(6 * $a) + .03 * sin($y / 23 + $a * 2); my $h = ($y + 70) / 350; [$x * $k * .96, $y, $z * $k + 58 * $h * $h - 14] };
$BEND = $lean;
lathe(sub { my ($i, $j) = @_; my $f = ($j + .5) / 16; (abs($f - .75) < .13 && $i > 0 && $i < 6) ? 'belly' : 'bark' }, 16, 60, $no, [0,0,0], [0,1,0], [-70,14],[-52,58],[-6,98],[52,112],[112,102],[172,78],[226,50],[268,40]);
$BEND = undef;
# Shoulders and hips that the limbs grow out of
for my $s (-1, 1) { tube('bark2', [30,34,26], 7, $no, [$s*50,150,16],[$s*84,164,20],[$s*108,160,26]); for my $z (-1, 1) { tube('bark2', [34,36,30], 7, $no, [$s*36,-26,$z*30],[$s*70,-14,$z*52],[$s*92,-4,$z*66]) } }
cone('thorn', 5, 13, [$_->[0]*62,$_->[1],$_->[2]], [$_->[0]*104,$_->[1]+44,$_->[2]-36]) for [1,206,2],[-1,206,2],[1,96,-66],[-1,96,-66];
cone('thorn', 5, 14, [0,$_->[0],$_->[1]], [0,$_->[0]+38,$_->[1]-62]) for [210,-24],[140,-70],[60,-102];

$part = 'neck_sprout'; tube('bark2', [34,38,33,34], 8, $no, [0,0,-12],[0,0,24],[0,0,60],[0,0,92]);
cone('thorn', 4, 9, [0,34,40], [0,66,18]);

# A cup that holds the petals, with small leaves around it
$part = 'head_sprout'; lathe('petal2', 12, 50, {open=>1}, [0,0,0], [0,0,1], [-46,.4],[-46,26],[-20,40],[14,54],[24,50]);
{ # The gullet, seen from the inside, with a ring of small teeth
    my $n = @{$P{$part}};
    lathe('flesh', 12, 60, {open=>1}, [0,0,0], [0,0,1], [24,50],[19,43],[6,36]);
    lathe('throat', 12, 60, {open=>1}, [0,0,0], [0,0,1], [6,36],[-20,25],[-42,.4]);
    for my $t (@{$P{$part}}[$n .. $#{$P{$part}}]) { $t->[3] = [map { vmul($_, -1) } @{$t->[3]}] }
    for my $k (0 .. 9) { my $a = $k * $pi / 5; my ($c, $s) = (cos $a, sin $a); cone('tooth', 4, 5.5, [43*$c,43*$s,17], [23*$c,23*$s,24 + 4 * ($k % 2)]) }
}
for my $k (0 .. 5) { my $a = $k * $pi / 3 + .52; my ($c, $s) = (cos $a, sin $a); leaf('leaf', 92, 30, -.25, [40*$c,40*$s,-6], [$c*.95,$s*.95,-.55], [$c*.4,$s*.4,.9]) }
tube('flesh', [15,11,9,13,3], 6, $no, [0,0,-6],[0,-6,60],[0,4,112],[0,14,146],[0,16,160]);

# A quarter of the bud. +Y is the outside.
$part = 'petal_sprout';
my @R = ([0,47],[36,74],[84,90],[136,82],[186,54],[222,24],[246,5]); my (@o, @i); my $N = 6;
for my $q (@R) { my ($z, $r) = @$q; my $in = $r > 12 ? $r - 9 : $r * .5; push @o, [map { my $a = ($_ / $N - .5) * $pi / 2; [$r * sin $a, $r * cos($a), $z] } 0 .. $N]; push @i, [map { my $a = ($_ / $N - .5) * $pi / 2; [$in * sin $a, $in * cos($a), $z] } 0 .. $N] }
skin(sub { $_[1] == 2 || $_[1] == 3 ? 'petal2' : 'petal' }, 0, @o); for my $t (@T) { my $g = [map { ($t->[0][$_] + $t->[1][$_] + $t->[2][$_]) / 3 } 0 .. 2]; if (dot($t->[3], [$g->[0],$g->[1],0]) < 0) { @$t[1,2] = @$t[2,1]; $t->[3] = vmul($t->[3], -1) } } done(60, undef);
skin('flesh', 0, @i); for my $t (@T) { my $g = [map { ($t->[0][$_] + $t->[1][$_] + $t->[2][$_]) / 3 } 0 .. 2]; if (dot($t->[3], [$g->[0],$g->[1],0]) > 0) { @$t[1,2] = @$t[2,1]; $t->[3] = vmul($t->[3], -1) } } done(60, undef);
for my $e (0, $N) { for my $k (0 .. $#R - 1) { Q($o[$k][$e], $o[$k+1][$e], $i[$k+1][$e], $i[$k][$e], 'flesh') } done(60, [0,60,110]) }
for my $s (-1, 1) { for my $z (30, 68, 106, 144, 180, 210) { my $r = 0; for my $k (0 .. $#R - 1) { my ($a, $b) = @R[$k, $k+1]; $r = $a->[1] + ($b->[1] - $a->[1]) * ($z - $a->[0]) / ($b->[0] - $a->[0]) if $z >= $a->[0] && $z <= $b->[0] } $r -= 5; my $a = $s * $pi / 4 * .9; my $l = 34 + 10 * sin($z); $l = $r * .8 if $l > $r * .8;
    cone('tooth', 4, 7.5, [$r * sin $a, $r * cos($a), $z], [($r - $l) * sin($a), ($r - $l) * cos($a), $z + 6]) } }

$part = 'thigh_sprout'; tube('bark', [26,34,28,24,31,20], 8, $no, [0,0,-14],[0,3,30],[0,8,110],[0,8,190],[0,2,250],[0,0,284]); cone('thorn', 5, 12, [0,24,250], [0,74,286]);
$part = 'shin_sprout'; tube('bark2', [22,27,22,17,19,13], 7, $no, [0,0,-12],[0,4,30],[0,6,130],[0,4,240],[0,2,320],[0,0,362]);
for my $k (0 .. 4) { my $a = $k * 2 * $pi / 5 + $pi / 2; my ($c, $s) = (cos $a, sin $a); tube('bark2', [11,9,3], 5, $no, [0,0,330],[34*$c,34*$s,346],[86*$c,86*$s,372]) }
cone('thorn', 4, 8, [0,16,150], [0,46,130]); cone('thorn', 4, 8, [12,-8,230], [36,-24,214]);

$part = 'arm_sprout'; tube('bark2', [22,24,19,20,16], 7, $no, [0,0,-10],[0,0,30],[0,5,90],[0,3,150],[0,0,182]);
cone('thorn', 4, 8, [0,20,60], [0,48,42]); cone('thorn', 4, 8, [14,-10,120], [40,-24,104]); cone('thorn', 4, 8, [-14,-10,100], [-40,-22,82]);
$part = 'claw_sprout'; tube('bark2', [17,21,15], 7, $no, [0,0,-8],[0,2,22],[0,2,50]);
for my $k ([0,1,1.25],[.9,-.5,1],[-.9,-.5,1]) { my ($x, $y, $l) = @$k; tube('thorn', [13,12,8,1], 5, $no, [6*$x,6*$y,38],[30*$x*$l,30*$y*$l,84*$l],[28*$x*$l,28*$y*$l,132*$l],[4*$x*$l,2*$y*$l,180*$l]) }

$part = 'leaf_sprout'; leaf('leaf', 250, 62, .42, [0,0,-6], [0,0,1], [0,1,0]);
# Seeds that glow, in two rows above the mouth
$part = 'glow_sprout'; for my $e ([22,58,-2,11],[-22,58,-2,11],[46,40,-10,9],[-46,40,-10,9],[0,64,-16,8]) { my ($x, $y, $z, $r) = @$e; my $d = norm([$x,$y,22]); lathe('eye', 7, 90, $no, [$x,$y,$z], $d, [-$r,2],[-.5*$r,.87*$r],[.4*$r,.9*$r],[$r,1]); lathe('pupil', 5, 90, $no, vadd([$x,$y,$z], vmul($d, .55*$r)), $d, [0,.42*$r],[.56*$r,1]) }
$part = 'bean_sprout'; { my $b = sub { my ($x, $y, $z) = @{$_[0]}; [$x, $y - $z * $z / 60, $z] }; $BEND = $b; lathe('bean', 8, 90, $no, [0,0,0], [0,0,1], [-34,3],[-26,14],[-10,18],[10,18],[26,14],[34,3]); $BEND = undef; leaf('sprig', 34, 9, .3, [0,12,6], [0,.7,.7], [0,.7,-.7]) }
# A stretched belly with veins, and the same for someone made of wood
$M{skin} = [[236,168,132],0,'vein',0]; $M{wood} = [[150,104,58],0,'bark',90];
{ my @p; for my $y (0 .. 31) { for my $x (0 .. 31) { my $v = 236 + rand(14); for my $k (0 .. 3) { my $c = $k * 8 + 4 + 2.6 * sin($y * .45 + $k * 2) + 1.2 * sin($y * 1.1 + $k); my $d = abs($x - $c); $v = 178 + $d * 40 if $d < 1.2 && ($k + int($y / 9)) % 3 } push @p, [$v > 255 ? 255 : int $v, int($v * .8 + 40 * ($v > 200)) > 255 ? 255 : int($v * .8 + 40 * ($v > 200)), int($v * .84 + 30 * ($v > 200)) > 255 ? 255 : int($v * .84 + 30 * ($v > 200))] } } $X{vein} = [32, 32, \@p] }
for my $k (['belly_skin_sprout', 'skin'], ['belly_wood_sprout', 'wood']) { $part = $k->[0]; lathe($k->[1], 14, 90, $no, [0,0,0], [0,0,1], map { my $a = $pi * $_ / 9; [-100 * cos $a, 100 * sin($a) + .4] } 0 .. 9) }
$part = 'rib_sprout'; $M{bone} = [[236,226,200],50]; tube('bone', [6,7,6,2], 5, $no, [0,0,0],[22,6,20],[34,0,52],[30,-8,84]);

if ($png) {
    # The same pose as in the game: matrices as [x axis, y axis, z axis, position]
    my $id = [[1,0,0],[0,1,0],[0,0,1],[0,0,0]];
    my $ap = sub { my ($m, $p) = @_; vadd($m->[3], vadd(vmul($m->[0], $p->[0]), vadd(vmul($m->[1], $p->[1]), vmul($m->[2], $p->[2])))) };
    my $rt = sub { my ($m, $v) = @_; vsub($ap->($m, $v), $m->[3]) };
    my $mul = sub { my ($m, $l) = @_; [$rt->($m, $l->[0]), $rt->($m, $l->[1]), $rt->($m, $l->[2]), $ap->($m, $l->[3])] };
    my $rx = sub { my ($c, $s) = (cos $_[0], sin $_[0]); [[1,0,0],[0,$c,$s],[0,-$s,$c],[0,0,0]] }; my $ry = sub { my ($c, $s) = (cos $_[0], sin $_[0]); [[$c,0,-$s],[0,1,0],[$s,0,$c],[0,0,0]] }; my $rz = sub { my ($c, $s) = (cos $_[0], sin $_[0]); [[$c,$s,0],[-$s,$c,0],[0,0,1],[0,0,0]] };
    my $tr = sub { [[1,0,0],[0,1,0],[0,0,1],[@_]] };
    my $look = sub { my ($a, $b) = @_; my $z = norm(vsub($b, $a)); my $x = norm(cross([0,1,0], $z)); [$x, cross($z, $x), $z, $a] };
    my $pose = sub { my ($open, $up) = @_; my @s; my $dr = sub { my ($p, $m) = @_; push @s, map { my $t = $_; [(map { $ap->($m, $t->[$_]) } 0 .. 2), [map { $rt->($m, $_) } @{$t->[3]}], $t->[4], $t->[5]] } @{$P{$p}} };
        my $b = $mul->($tr->(0,350,0), $rx->(.12 - $up * .3)); $dr->('body_sprout', $b);
        for my $s (-1, 1) { for my $z (-1, 1) { my $h = $ap->($b, [$s*92,-4,$z*66]); my $f = [$s*225,0,$z*175]; my $d = vsub($f, $h); my $l = sqrt(dot($d, $d)); my ($A, $B) = (270, 375); $l = $A + $B - 1 if $l > $A + $B - 1; my $u = norm($d); my $n = norm(vsub([$s*.35,1,$z*.2], vmul($u, dot([$s*.35,1,$z*.2], $u)))); my $c = ($A*$A + $l*$l - $B*$B) / (2*$A*$l); my $k = vadd($h, vadd(vmul($u, $c*$A), vmul($n, sqrt(1 - $c*$c)*$A))); $dr->('thigh_sprout', $look->($h, $k)); $dr->('shin_sprout', $look->($k, $f)) }
            my $m = $mul->($b, $mul->($tr->($s*108,160,26), $mul->($ry->($s*(.9 - $up*.2)), $rx->(-.7 - $up*.7)))); for my $k (0 .. 3) { $dr->($k < 3 ? 'arm_sprout' : 'claw_sprout', $m); $m = $mul->($m, $mul->($tr->(0,0,175), $mul->($ry->(-$s*.35), $rx->(.5 - $up*.15)))) } }
        for my $k (0 .. 4) { my $a = ($k - 2) * .55; $dr->('leaf_sprout', $mul->($b, $mul->($tr->(0,215 - abs($k-2)*14,10), $mul->($ry->($pi + $a), $rx->(-.95 + abs($k-2)*.12))))) }
        my $m = $mul->($b, $mul->($tr->(0,262,42), $rx->(-1.25 + $up*.1))); for my $k (0 .. 1) { $dr->("neck_sprout", $m); $m = $mul->($m, $mul->($tr->(0,0,84), $rx->(.55 - $up*.2))) }
        $m = $mul->($m, $tr->(0,0,40)); $dr->('head_sprout', $m); $dr->('glow_sprout', $m);
        for my $k (0 .. 3) { my $r = $mul->($m, $rz->($pi/4 + $k*$pi/2)); my $h = $mul->($r, $mul->($tr->(0,44,12), $mul->($rx->(-$open), $tr->(0,-44,0)))); $dr->('petal_sprout', $h) }
        \@s };
    my ($a, $b) = ($pose->(.25, 0), $pose->(1.0, 1)); sheet(560, 520, 3, 2);
    put($a, 2300, 430, 0, 0, .6, .12, 1050); put($a, 2300, 430, 1, 0, 1.57, .05, 1050); put($a, 2300, 430, 2, 0, 2.6, .2, 1050);
    put($b, 2300, 480, 0, 1, .5, .08, 1000); put($b, 2300, 480, 1, 1, 0, .02, 1000); put($b, 1300, 720, 2, 1, .5, 0, 1100); save($png);
}
emit($out); local $/; open my $f, '<', $out or die; my $c = <$f>; close $f;
$c =~ s{"vehicle_models.h"}{"sprout_models.h"}; $c =~ s{// Generated by.*}{// Generated by tools/make_sprout.pl. 10 units are 1 unit in the game.}; open $f, '>', $out; print $f $c; close $f;
(my $h = $out) =~ s/\.c$/.h/; open $f, '>', $h; print $f "#ifndef SPROUT_MODELS_H\n#define SPROUT_MODELS_H\n\n#include \"vehicle_models.h\"\n\n", (map { "extern Gfx ${_}_dl[];\n" } sort keys %P), "\n#endif\n"; close $f;
