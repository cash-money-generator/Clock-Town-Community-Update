# Works out how the textures of the townsfolk are placed on their models.
# make_folk_textures.pl <folder with the four objects> > src/folk_textures_data.h
use strict; use warnings;
my $dir = shift;
my %target = (LACE => 11, TWILL => 9, FRIZZ => 9, CLOTH => 6); # Or 5. Points of the fine texture for each unit of the world
my %kind = (
 cne => { '33C','HAIR','37C','SKIN','3BC','SKIN','3FC','FACE','23D0','FACE','24D0','SKIN','2FC','SKIN','47C','CLOTH','4BC','LACE' },
 bob => { '308','SKIN','348','FRIZZ','388','FACE','788','SKIN','1FC8','SKIN','20C8','CLOTH','21C8','CLOTH','2208','CLOTH' },
 ahg => { '200','HAIR','300','HAIR','400','SKIN','440','SKIN','780','SKIN','880','CLOTH','8C0','LEATHER','900','TWILL','B00','LEATHER',
          '46C8','SKIN','4848','SKIN','4888','FACE','4A88','FACE','4B88','HAIR' },
 boj => { '9848','SKIN','9A40','SKIN','9C80','HAIR','9E00','FACE','9F00','FACE','65B0','SKIN','65F0','CLOTH','6030','SKIN','66F0','LEATHER','6730','TWILL' },
);
my %lists = (
 cne => [qw(1300 2860 1608 16E8 1808 18C8 19A8 1AC8 1B88 2300)],
 bob => [qw(3B78 3F68 40B0 41E0 4310 4458 4588 46B8 4E28)],
 ahg => [qw(2FF0 5408 5628 3400 3570 36A0 37D8 3948 3A78 3BB0 3DD8 3F18 4048 4180 42C0 43F0 4528)],
 boj => [qw(B3E8 B660 8778 88C0 89C8 8AD0 8C18 8D20 8E28 9000 9118 9228 9330 9448 9558 9660)],
);
sub median { my @v = sort { $a <=> $b } @_; return @v ? $v[@v / 2] : 1; }
sub shift_for { my($k, $d) = @_; my $TARGET = $target{$k} || 5; $d = 0.05 if $d < 0.05; my $n = int(log($TARGET / $d) / log(2) + 100.5) - 100; $n = 5 if $n > 5; $n = -3 if $n < -3; return $n > 0 ? 16 - $n : -$n; }
print "// Made by tools/make_folk_textures.pl\n\n";
for my $name (qw(cne bob ahg boj)) {
    local $/; open my $h, '<:raw', "$dir/object_$name" or die; my $o = <$h>;
    print "static FolkMaterial sMaterials_$name\[] = {\n";
    for my $list (@{$lists{$name}}) {
        my $p = hex $list; my($tlut, $use) = (0xFFFF, 0); my $m; my @v; my @all;
        while (1) {
            my($a, $b) = unpack 'NN', substr($o, $p, 8); my $at = $p; $p += 8; my $c = $a >> 24;
            last if $c == 0xDF;
            if ($c == 0xE3) { $use = $b ? 1 : 0; }
            elsif ($c == 0xFD) {
                my($next) = unpack 'N', substr($o, $p + 16, 4);
                if (($next >> 24) == 0xF0 || (unpack('N', substr($o, $p + 24, 4)) >> 24) == 0xF0) { $tlut = $b & 0xFFFFFF; for (@all) { $_->{tlut} = $tlut if $_->{tlut} == 0xFFFF; } next; }
                my($t0, $t1) = unpack 'NN', substr($o, $p + 32, 8); my($s0, $s1) = unpack 'NN', substr($o, $p + 40, 8);
                die sprintf('%s %X', $name, $at) unless ($t0 >> 24) == 0xF5 && ($s0 >> 24) == 0xF2;
                $m = { at => $at, tex => $b & 0xFFFFFF, seg => $b >> 24, tlut => $tlut, siz => ($t0 >> 19) & 3, fmt => ($t0 >> 21) & 7,
                       cs => ($t1 >> 8) & 3, ct => ($t1 >> 18) & 3, w => ((($s1 >> 12) & 0xFFF) >> 2) + 1, h => (($s1 & 0xFFF) >> 2) + 1, gs => [], gt => [], sy => 0, ty => 0 };
                push @all, $m;
            }
            elsif ($c == 1) { my $n = ($a >> 12) & 0xFF; my $s = (($a & 0xFF) >> 1) - $n; my $q = $b & 0xFFFFFF;
                for (0 .. $n - 1) { my @x = map { $_ > 32767 ? $_ - 65536 : $_ } unpack 'n8', substr($o, $q + 16 * $_, 16); $v[$s + $_] = \@x; } }
            elsif ($c == 5 || $c == 6) {
                for my $w ($c == 5 ? ($a) : ($a, $b)) {
                    my($i, $j, $k) = map { $v[$_ / 2] } (($w >> 16) & 255, ($w >> 8) & 255, $w & 255); next unless $m && $i && $j && $k;
                    # Texture coordinates per unit of distance, along the surface
                    my @e = map { ($j->[$_] - $i->[$_]) / 100 } 0 .. 2; my @f = map { ($k->[$_] - $i->[$_]) / 100 } 0 .. 2;
                    my($ee, $ef, $ff) = (0, 0, 0); for (0 .. 2) { $ee += $e[$_] ** 2; $ef += $e[$_] * $f[$_]; $ff += $f[$_] ** 2; }
                    my $det = $ee * $ff - $ef ** 2; next if $det < 1e-4;
                    for my $x (4, 5) { my($d, $g) = (($j->[$x] - $i->[$x]) / 32, ($k->[$x] - $i->[$x]) / 32);
                        my $p1 = ($d * $ff - $g * $ef) / $det; my $p2 = ($g * $ee - $d * $ef) / $det;
                        my @gr = map { $p1 * $e[$_] + $p2 * $f[$_] } 0 .. 2; my $len = sqrt($gr[0] ** 2 + $gr[1] ** 2 + $gr[2] ** 2);
                        push @{$m->{$x == 4 ? 'gs' : 'gt'}}, $len; $m->{$x == 4 ? 'sx' : 'tx'} += abs($gr[0]) / ($len + 1e-6); }
                }
            }
        }
        for $m (@all) {
            my $key = sprintf '%X', $m->{tex}; my $k = $m->{seg} == 0x0A ? 'FACE' : $kind{$name}{$key} or die "$name $key";
            # Hair grows along the x axis of the head.
            $k = 'HAIR_ACROSS' if $k eq 'HAIR' && ($m->{sx} || 0) > ($m->{tx} || 0);
            printf "    { 0x%X, 0x%X, 0x%X, FOLK_%s, %d, %d, %d, %d, %d, %d, %d, %d },\n", $m->{at}, $m->{seg} == 0x0A ? 0 : $m->{tex}, $m->{fmt} == 2 ? $m->{tlut} : 0xFFFF, $k, $m->{fmt}, $m->{siz},
                $m->{w}, $m->{h}, $m->{cs}, $m->{ct}, shift_for($k, median(@{$m->{gs}})), shift_for($k, median(@{$m->{gt}}));
        }
    }
    print "};\n\nstatic u16 sLists_$name\[] = { ", join(', ', map { "0x$_" } @{$lists{$name}}), " };\n\n";
}
