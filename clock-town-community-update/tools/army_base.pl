# The plain tank and helicopter that army_details.pl starts from. make_army_models.pl runs both.
# 10 units are 1 unit in the game. The front is +Z.
use strict; use FindBin; use lib $FindBin::Bin; require 'model_kit.pl'; our (%P, $part, %M, %X, @T);
srand(11); my $mi = { mirror => 1 }; my $no = {};
sub mk { my ($n, $w, $h, $f) = @_; $X{$n} = [$w, $h, [map { my $y = $_; map { my $v = $f->($_, $y); ref $v ? [map { int($_ < 0 ? 0 : $_ > 255 ? 255 : $_) } @$v] : int($v < 0 ? 0 : $v > 255 ? 255 : $v) } 0..$w-1 } 0..$h-1]] }
# Blobs that repeat at the edges
my @blob = map { [rand(32), rand(32), 3 + rand(4), 2 + rand(3), rand(3), int(rand(2))] } 1..11;
mk('camo', 32, 32, sub { my ($x, $y) = @_; my $c = [205, 180, 130];
    for my $b (@blob) { my ($dx, $dy) = ($x - $b->[0], $y - $b->[1]); $dx -= 32 * POSIX::floor($dx/32 + .5); $dy -= 32 * POSIX::floor($dy/32 + .5);
        my ($s, $k) = (sin $b->[4], cos $b->[4]); my ($u, $v) = ($dx*$k + $dy*$s, $dy*$k - $dx*$s); $c = $b->[5] ? [112, 108, 68] : [140, 100, 62] if ($u/$b->[2]/1.5)**2 + ($v/$b->[3])**2 < 1 }
    my $n = rand(14) - 7; [map { $_ + $n } @$c] });
mk('tread', 16, 16, sub { my ($x, $y) = @_; my $e = $y % 8; ($e < 2 ? 70 : $e < 5 ? 215 : 160) - (($x == 5 || $x == 10) ? 60 : 0) + rand(20) });
mk('grille', 16, 16, sub { my ($x, $y) = @_; ($y % 4 < 2 ? 60 : 190) + rand(20) });
mk('env', 16, 16, sub { my ($x, $y) = @_; my $k = $y/15; $k < .45 ? 215 - 120*$k : $k < .55 ? 90 : 60 + 60*($k - .55) });
%M = (camo => [[255,255,255],0,'camo',420], tread => [[92,88,80],0,'tread',150], dark => [[26,25,24],0], gun => [[58,56,50],30], wheel => [[120,106,76],0], rubber => [[34,34,34],0], hole => [[8,8,8],0],
      grille => [[95,85,60],0,'grille',90], lamp => [[255,250,220],0], lamp2 => [[120,190,120],0], red => [[190,20,16],40], glasses => [[30,42,52],190],
      white => [[222,224,228],90], navy => [[20,24,38],110], win => [[16,24,34],95], silver => [[150,154,160],130], blade => [[40,40,44],40], tip => [[225,190,40],0],
      skin => [[220,170,125],0], coat => [[150,46,36],0], helm => [[160,162,175],120]);

# ---- Tank. The body is on the ground, the turret turns around its own origin and the barrel tips around its own.
$part = 'hull_tank';
plate('camo', -300, 300, 10, $no, [-880,190],[-850,345],[-760,385],[380,385],[880,265],[900,215],[780,110],[-760,110]);
plate('camo', 300, 500, 12, $mi, [-890,330],[-850,372],[520,372],[860,300],[890,262],[520,322],[-850,322]);
for my $k (0..4) { my $z = -800 + 262*$k; box('camo', 486, 504, 168 + ($k == 4 ? 20 : 0), 326, $z, $z + 252, $mi, 5) }
box('grille', -230, 230, 384, 396, -800, -480, $no, 3); box('dark', -255, 255, 180, 320, -893, -878, $no, 3);
box('camo', 90, 250, 386, 402, 330, 440, $mi, 4); box('gun', -60, 60, 386, 410, 395, 445, $no, 6); # Hatches, and the driver's periscope
for my $s (1) { lathe('gun', 10, 50, $mi, [390,364,640], [0,0,1], [-30,24],[14,34],[22,34]); lathe('lamp', 10, 50, $mi, [390,364,660], [0,0,1], [2,28],[5,20],[7,4]) }
box('red', 380, 450, 300, 330, -900, -886, $mi, 3); tube('gun', 14, 6, $mi, [200,190,890],[200,190,930],[200,150,940]);
tube('gun', 26, 8, $mi, [330,398,-880],[330,398,-640]); # Exhausts
# Spare track links across the front plate
for my $k (-2..2) { my $x = 88*$k; box('dark', $x - 38, $x + 38, 292, 352, 700, 735, $no, 5) }

$part = 'tracks_tank';
{ my @o; my $arc = sub { my ($z, $y, $r, $a, $b, $n) = @_; push @o, map { my $t = ($a + ($b - $a)*$_/$n)*3.14159265/180; [$z + $r*cos($t), $y + $r*sin($t)] } 0..$n };
  $arc->(760, 200, 105, 65, -55, 5); $arc->(560, 92, 92, -75, -90, 1); $arc->(-600, 92, 92, -90, -105, 1); $arc->(-780, 195, 105, -125, -245, 5);
  # Texture coordinates follow the belt, so that it can roll. One link is 75 long, and the texture has two.
  my @len = (0); push @len, $len[-1] + sqrt(($o[$_][0]-$o[$_-1][0])**2 + ($o[$_][1]-$o[$_-1][1])**2) for 1..$#o; push @o, $o[0]; push @len, $len[-1] + sqrt(($o[-1][0]-$o[-2][0])**2 + ($o[-1][1]-$o[-2][1])**2);
  my $fit = int($len[-1]/150 + .5)/$len[-1];
  for my $s (-1, 1) { my ($x0, $x1) = (325*$s, 478*$s);
    for my $i (0..$#o-1) { my ($a, $b) = @o[$i, $i+1]; my ($d, $e) = ($b->[0]-$a->[0], $b->[1]-$a->[1]); my $l = sqrt($d*$d + $e*$e) || 1; my @n = (0, $d/$l, -$e/$l); # outwards
      my $g = [0, ($a->[1]+$b->[1])/2 - 160, ($a->[0]+$b->[0])/2]; @n = map { -$_ } @n if $n[1]*$g->[1] + $n[2]*$g->[2]*.05 < 0;
      my @q = ([$x0,$a->[1],$a->[0]], [$x1,$a->[1],$a->[0]], [$x1,$b->[1],$b->[0]], [$x0,$b->[1],$b->[0]]); my @u = ([0,$len[$i]*$fit],[1,$len[$i]*$fit],[1,$len[$i+1]*$fit],[0,$len[$i+1]*$fit]);
      for my $t ([0,1,2],[0,2,3]) { push @{$P{$part}}, [@q[@$t], [([@n]) x 3], 'tread', [@u[@$t]]] } } } }
$part = 'wheels_tank';
for my $z (map { -600 + 193*$_ } 0..6) { lathe(sub { $_[0] == 0 || $_[0] == 1 ? 'rubber' : 'wheel' }, 10, 40, { open => 1, mirror => 1 }, [0,94,$z], [1,0,0], [380,86],[452,86],[454,62],[440,56],[456,1]) }
for my $q ([760,200],[-780,195]) { lathe('wheel', 10, 40, { open => 1, mirror => 1 }, [0,$q->[1],$q->[0]], [1,0,0], [380,92],[452,92],[446,60],[462,1]) }

$part = 'turret_tank';
{ my @o = ([120,430],[330,250],[392,-60],[372,-380],[250,-460]); my $ring = sub { my ($y, $k, $dz) = @_; my @h = map { [$_->[0]*$k, $y, $_->[1]*$k + $dz] } @o; [@h, map { mir($_) } reverse @h] };
  my @r = ($ring->(0,.80,0), $ring->(22,.86,0), $ring->(92,1,0), $ring->(118,1,-4), $ring->(226,.80,-34), $ring->(236,.74,-36)); skin('camo', 1, @r); cap('camo', $r[-1], 0); done(26, [0,80,-20]); }
box('camo', -250, 250, 40, 180, -640, -440, $no, 14); box('gun', -262, 262, 60, 76, -652, -440, $no, 4); box('gun', -262, 262, 140, 154, -652, -440, $no, 4); # Bustle with its rails
lathe('camo', 14, 40, $no, [150,226,-120], [0,1,0], [0,104],[40,98],[52,80]); lathe('gun', 12, 40, $no, [150,226,-120], [0,1,0], [50,66],[64,60],[68,10]); # Commander
lathe('camo', 12, 40, $no, [-165,226,-90], [0,1,0], [0,84],[16,80],[20,20]); box('glasses', -200, -110, 226, 278, 90, 150, $no, 8);
tube('gun', [9,9,6,6], 6, $no, [150,330,-60],[150,336,40],[150,338,60],[150,342,240]); box('gun', 128, 172, 304, 350, -110, 20, $no, 6); box('dark', 178, 214, 300, 340, -70, -10, $no, 4); # Machine gun
tube('gun', [6,3], 4, $no, [-250,170,-420],[-262,760,-560]); # Antenna
for my $k (0..3) { my $a = $k*.16; my @p = (350 - 10*$k, 150 + ($k % 2)*34, 110 - 34*$k); tube('gun', 17, 7, $mi, [@p], [$p[0] + 62*cos($a), $p[1] + 34, $p[2] + 62*sin(.6 + $a)]) } # Smoke launchers

$part = 'barrel_tank'; # From where it leaves the turret
box('camo', -112, 112, -76, 74, -70, 96, $no, 22);
lathe(sub { $_[0] < 2 ? 'gun' : 'camo' }, 12, 40, $no, [0,0,0], [0,0,1], [90,62],[130,58],[140,40],[420,38],[430,54],[600,54],[612,37],[940,33],[950,43],[1010,43]);
lathe('hole', 10, 40, $no, [0,0,1008], [0,0,1], [0,1],[3.5,30],[4,1]);

# ---- Helicopter. The origin is under the middle of the rotor, level with the skids.
$part = 'body_heli';
my @z = ([640,26,150,196,2.2],[600,88,112,238,2.4],[520,136,86,300,2.6],[400,164,70,372,2.9],[250,174,62,418,3.2],[60,174,62,430,3.4],[-120,170,66,428,3.4],[-250,146,110,420,3.0],[-360,92,196,404,2.6],[-460,58,262,390,2.3],[-760,42,292,376,2.2],[-1090,28,322,366,2.0]);
loft(sub { my ($i, $j) = @_; my $a = ($j + 1)*22.5; $a = 360 - $a if $a > 270; $a = 180 - $a if $a > 90; # degrees above the horizon
    return 'win' if $i >= 1 && $i <= 3 && $a > 8 && $a < 80; return 'win' if $i >= 4 && $i <= 5 && $a > 12 && $a < 48 && 0; $a > -8 && $i < 9 ? 'white' : 'navy' }, 40, $no, map { sec($_->[0], @$_[1..4], 16) } @z);
box('win', 171, 178, 286, 382, 150, 236, $mi, 6);
box('dark', 168, 177, 96, 388, -110, 130, $mi, 6); # The open doors
loft('white', 40, $no, sec(210,60,410,440,2.4,12), sec(120,98,404,506,2.8,12), sec(-140,100,404,516,2.8,12), sec(-330,52,392,440,2.4,12)); # Engine
for my $s (1) { lathe('hole', 8, 40, $mi, [98,470,20], [1,0,0], [0,26],[4,26],[5,2]); tube('gun', 24, 6, $mi, [70,486,-150],[104,508,-220],[116,520,-260]) }
tube('gun', 20, 8, $no, [0,505,0],[0,620,0]);
plate('navy', -7, 7, 3, $no, [-1010,360],[-1130,640],[-1220,640],[-1180,340],[-1240,170],[-1170,170],[-1080,320]); # Fin
box('white', 20, 260, 336, 348, -930, -820, $mi, 4); box('navy', 254, 268, 270, 430, -960, -810, $mi, 4);
tube('silver', 13, 5, $mi, map { [@$_] } curve(3, [205,60,560],[215,14,500],[215,8,300],[215,8,-300],[215,12,-360])); # Skids
for my $q (260, -140) { tube('silver', 11, 4, $mi, [120,82,$q],[190,50,$q],[215,10,$q]) }
lathe('gun', 10, 40, $no, [0,56,420], norm([0,-.75,.66]), [-20,30],[24,42],[38,42]); lathe('lamp', 10, 40, $no, [0,56,420], norm([0,-.75,.66]), [36,36],[41,24],[43,2]); # Searchlight
box('red', -10, 10, 640, 656, -1205, -1165, $no, 4); # Beacon
# The windshield is a part of its own, so that it can be see-through while someone flies it.
$P{glass_heli} = [grep { $_->[4] eq 'win' && $_->[0][2] > 240 } @{$P{body_heli}}];
$P{windshield_heli} = $P{glass_heli};
$P{body_heli} = [grep { !($_->[4] eq 'win' && $_->[0][2] > 240) } @{$P{body_heli}}];
# The mounts of the guns in the doors. A real guard sits behind each; the figure is only there for areas without memory for a guard.
{ my $x = 176; tube('gun', 7, 6, $mi, [$x + 81,236,0],[$x + 40,150,0],[$x + 2,112,0]);
  # The gun itself, once, around the pin that it turns on. It points at +Z.
  $part = 'doorgun_heli'; box('gun', -10, 10, -2, 20, -22, 50, $no, 4); box('dark', -7, 7, 20, 25, -10, 34, $no, 2); lathe('gun', 8, 40, $no, [0,-12,0], [0,1,0], [0,9],[12,11]);
  lathe('gun', 8, 40, $no, [0,12,48], [0,0,1], [0,9],[44,9],[46,5],[68,5],[69,8],[76,8],[77,3]); box('olive2', 12, 40, -16, 12, -8, 28, $no, 3); box('gun', 8, 24, 8, 14, 4, 18, $no, 2); # Barrel and ammunition
  for my $s (-1, 1) { tube('dark', 4.5, 6, $no, [15*$s,-9,-38],[15*$s,23,-38]) } tube('gun', 3, 5, $no, [-15,20,-38],[15,20,-38]); tube('gun', 3, 5, $no, [-15,-4,-38],[15,-4,-38]); tube('gun', 4, 5, $no, [0,8,-20],[0,8,-38]);
  $part = 'gunner_heli'; loft('coat', 45, $mi, map { [map { [$_->[0] + $x - 20, $_->[2] - 10, $_->[1]] } @$_] } sec(150,40,-34,34,2.6,8), sec(200,46,-46,46,2.6,8), sec(262,42,-54,54,2.6,8), sec(284,22,-24,24,2.4,8));
  for my $o (-22, 22) { tube('dark', [22,20,16], 4, $mi, [$x - 14,156,$o],[$x + 34,150,$o + 4],[$x + 42,62,$o + 6]); tube('coat', [17,15,13], 4, $mi, [$x - 12,250,$o*2.2],[$x + 26,214,$o*2.0 + 6],[$x + 66,236,$o*.7 + 4]) }
  lathe('skin', 7, 50, $mi, [$x - 14,276,0], [0,1,0], [0,17],[14,26],[34,29]); lathe('helm', 7, 50, $mi, [$x - 14,306,0], [0,1,0], [-6,38],[6,35],[26,27],[38,12],[52,3]); }

# What is behind the glass, only drawn then: floor, seat, wall behind it, dashboard and a wheel where the hands go
$part = 'cabin_heli';
box('dark', -96, 96, 90, 98, 215, 500, $no, 2); box('dark', -130, 130, 96, 380, 205, 215, $no, 3);
box('rubber', -46, 46, 96, 106, 290, 385, $no, 4); box('rubber', -44, 44, 104, 262, 268, 284, $no, 6); box('rubber', -22, 22, 262, 312, 270, 284, $no, 5);
box('gun', -100, 100, 150, 214, 470, 505, $no, 8); box('dark', -94, 94, 158, 208, 466, 472, $no, 1);
for my $x (-66, -22, 22, 66) { lathe('lamp2', 8, 50, $no, [$x,184,466], [0,0,-1], [0,16],[2,15]) }
tube('gun', 6, 6, $no, [0,150,480],[0,186,424]);
tube('gun', 4.5, 6, $no, map { my $a = $_*3.14159265/6; [30*cos($a), 189 + 28*sin($a), 424 + 9*sin($a)] } 0..12);

$part = 'rotor_heli'; # Around Y
lathe('gun', 8, 40, $no, [0,0,0], [0,1,0], [-14,30],[16,30],[22,14]);
for my $s (-1, 1) { my $r = sub { my ($x, $k) = @_; map { [$s*$x, $_->[0], $s*$_->[1]*$k] } [-3,34],[7,30],[3,-36],[-5,-34] };
    my @r = ([$r->(20,.5)],[$r->(120,1)],[$r->(1140,1)],[$r->(1225,.9)]); skin(sub { $_[0] == 2 ? 'tip' : 'blade' }, 1, @r); cap('tip', $r[-1], 0); done(30, 'solid') }
$part = 'tailrotor_heli'; # Around X
lathe('gun', 6, 40, $no, [0,0,0], [1,0,0], [-16,14],[16,14]);
for my $s (-1, 1) { box('blade', -3, 3, $s > 0 ? 10 : -190, $s > 0 ? 190 : -10, -16, 16, $no, 2) }

my ($out, $png) = @ARGV;
if ($png) { my @tank = (map({ @{$P{$_}} } qw(hull_tank tracks_tank wheels_tank)), place('turret_tank', 0, 385, -40), place('barrel_tank', 0, 490, 330)); my @heli = (@{$P{body_heli}}, @{$P{$ENV{PILOT} ? 'cabin_heli' : 'glass_heli'}}, $ENV{PILOT} ? do { $M{glass} = [[90,120,150],60]; map { [@$_[0..3], 'glass', $_->[5]] } @{$P{glass_heli}} } : (), place('rotor_heli', 0, 625, 0), place('tailrotor_heli', 40, 350, -1130));
    if ($ENV{GUARD_TRIS}) { open my $f, '<', $ENV{GUARD_TRIS} or die; while (<$f>) { my ($m, @v) = split; for my $s (-1, 1) { push @heli, [(map { [($s*$v[$_*3 + 2] + $s*220)/1.35, $v[$_*3 + 1]/1.35, -$s*$v[$_*3]/1.35] } 0..2), [([$s*$v[11], $v[10], -$s*$v[9]]) x 3], $m] } } }
    else { push @heli, @{$P{gunner_heli}} }
    sheet(700, 470, 2, 3); if ($ENV{PILOT}) { open my $q, '<', $ENV{PILOT} or die; while (<$q>) { my ($m, @v) = split; push @heli, [[@v[0..2]],[@v[3..5]],[@v[6..8]],[([@v[9..11]]) x 3],$m] } }
    my $i = 0; for my $v ($ENV{PILOT} ? ([-.6,.2],[-1.35,.1],[-.1,.35]) : ([-.75,.25],[-1.5708,.05],[2.5,.4])) { put(\@tank, 3700, 330, 0, $i, $v->[0], $v->[1], 1150); put(\@heli, 4300, 330, 1, $i, $v->[0], $v->[1], 1150); $i++ } save($png) }
emit($out); local $/; open my $f, '<', $out or die; my $c = <$f>; close $f;
$c =~ s{"vehicle_models.h"}{"army_models.h"}; $c =~ s{// Generated by.*}{// Generated by tools/make_army_models.pl. 10 units are 1 unit in the game, and the front is +Z.}; open $f, '>', $out; print $f $c; close $f;
(my $h = $out) =~ s/\.c$/.h/; open $f, '>', $h; print $f "#ifndef ARMY_MODELS_H\n#define ARMY_MODELS_H\n\n#include \"vehicle_models.h\"\n\n", (map { "extern Gfx ${_}_dl[];\n" } sort keys %P), "\n#endif\n"; close $f;
