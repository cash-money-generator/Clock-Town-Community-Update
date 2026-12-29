# Makes src/vehicle_models.c and .h: perl tools/make_vehicle_models.pl src/vehicle_models.c
# The Grom SF was measured from photos; every texture is made from formulas in here.
# Small modelling kit: every solid gets smooth normals, with hard edges where faces meet at more than its crease angle.
use strict; use warnings; use Compress::Zlib; use POSIX ();
our %X;
our %M=( # colour, how much of the sky it mirrors (0-255), and maybe a texture: name, units per tile (0: stretched over the whole part)
 paint=>[[236,112,0],150],paint2=>[[236,112,0],150],black=>[[26,26,30],0,'grain',90],gloss=>[[20,20,24],50],matte=>[[34,34,38],0,'grain',70],dark=>[[13,13,15],0],trim=>[[62,62,68],60],silver=>[[165,168,176],150],
 tyre=>[[36,36,38],0,'rubber',50],seat=>[[52,51,54],0,'seat',26],tan=>[[128,74,44],0,'leather',110],gray=>[[108,110,118],0,'grain',80],tank=>[[78,80,88],0,'grain',80],gray2=>[[68,70,77],0,'grain',80],mask=>[[52,53,59],0,'grain',80],gold=>[[176,128,40],150],
 engine=>[[36,36,40],0,'metal',60],fins=>[[58,58,64],0,'fins',26],clutch=>[[50,50,55],0,'clutch',0],alu=>[[176,180,186],0,'metal',50],steel=>[[92,94,100],140],bronze=>[[74,66,58],0,'metal',40],red=>[[200,22,20],70],
 grip=>[[150,152,154],0,'seat',14],plate=>[[255,255,255],0,'plate',0],pad=>[[255,255,255],0,'pad',0],dash=>[[255,255,255],0,'dash',0],disc=>[[170,172,176],0,'disc',0],mesh=>[[60,60,66],0,'mesh',34],carbon=>[[58,58,64],0,'carbon',30],
 lamp=>[[255,255,255],0,'lamp',0],lamp2=>[[255,255,255],0,'lamp2',0],glow=>[[255,250,225],0],brake=>[[255,30,16],0],glass=>[[40,60,80],0],mirror=>[[120,140,160],255],amber=>[[230,110,10],60]);
@M{qw(arm arm2 cover coil coil2 chain chain2 grip2)}=([[50,50,56],18,'grain',90],[[36,36,40],12,'grain',90],[[42,42,47],70],[[22,22,25],45],[[196,140,34],110],[[206,160,72],100],[[96,76,42],50],[[34,34,37],0,'seat',14]);
our %P; our $part; my $obj=0;
our $D=$ENV{D}||'ABCDEF'; @M{qw(frame lampA lampB disc2 header sticker led lens)}=([[92,94,103],50],[[255,255,255],0,'lampA',0],[[255,255,255],0,'lampB',0],[[182,178,150],0,'disc',0],[[84,81,79],40,'metal',40],[[255,255,255],0,'sticker',0],[[235,150,40],0],[[225,215,190],0]);
# keeps only one side of what a mirrored piece of code makes
sub rside{my($s,$f)=@_; my $n=@{$P{$part}||[]}; $f->(); my @new=splice @{$P{$part}},$n; push @{$P{$part}},grep{($_->[0][0]+$_->[1][0]+$_->[2][0])*$s>0}@new}

sub vsub{[map{$_[0][$_]-$_[1][$_]}0..2]} sub vadd{[map{$_[0][$_]+$_[1][$_]}0..2]} sub vmul{my($a,$k)=@_;[map{$_*$k}@$a]}
sub dot{$_[0][0]*$_[1][0]+$_[0][1]*$_[1][1]+$_[0][2]*$_[1][2]}
sub cross{my($a,$b)=@_;[$a->[1]*$b->[2]-$a->[2]*$b->[1],$a->[2]*$b->[0]-$a->[0]*$b->[2],$a->[0]*$b->[1]-$a->[1]*$b->[0]]}
sub norm{my($a)=@_;my $l=sqrt(dot($a,$a))||1;[map{$_/$l}@$a]} sub mir{[-$_[0][0],$_[0][1],$_[0][2]]}
sub lerp{my($a,$b,$k)=@_;[map{$a->[$_]+($b->[$_]-$a->[$_])*$k}0..2]}
our @T; # triangles of the solid being built
our $BEND; sub T{my($a,$b,$c,$m)=@_; ($a,$b,$c)=map{$BEND->($_)}$a,$b,$c if $BEND; my $n=cross(vsub($b,$a),vsub($c,$a)); return if dot($n,$n)<.5; push @T,[$a,$b,$c,$n,$m];}
sub Q{my($a,$b,$c,$d,$m)=@_; T($a,$b,$c,$m);T($a,$c,$d,$m);}
sub key{sprintf'%.0f,%.0f,%.0f',map{$_*4}@{$_[0]}}
# finish the solid: $orient = 'solid' (outwards by volume), a reference point to face away from, or undef to keep the order
sub uvs{my($t,$bb)=@_; my $mt=$M{$t->[4]} or die "no material $t->[4]"; return [[0,0],[0,0],[0,0]] unless $mt->[2]; my $n=$t->[5]; my @a=map{abs}@$n; my $k=$a[0]>=$a[1]&&$a[0]>=$a[2]?0:$a[1]>=$a[2]?1:2; my($p,$q)=$k==0?(2,1):$k==1?(0,2):(0,1); if($mt->[3]){return [map{[$t->[$_][$p]/$mt->[3],-$t->[$_][$q]/$mt->[3]]}0..2]} my $c=$bb->{$t->[4]}; my $fl=($k==1&&$t->[4] eq 'plate'&&$D=~/F/)||($k==0&&$n->[0]>0)||($k==2&&$n->[2]<0); [map{my $u=($t->[$_][$p]-$c->[0][$p])/(($c->[1][$p]-$c->[0][$p])||1); [$fl?1-$u:$u,1-($t->[$_][$q]-$c->[0][$q])/(($c->[1][$q]-$c->[0][$q])||1)]}0..2]}
sub done{my($crease,$orient,%o)=@_; $crease=35 unless defined $crease; my @t=@T; @T=(); return unless @t;
 if(ref $orient){for my $t(@t){my $g=[map{($t->[0][$_]+$t->[1][$_]+$t->[2][$_])/3}0..2]; if(dot($t->[3],vsub($g,$orient))<0){@$t[1,2]=@$t[2,1];$t->[3]=vmul($t->[3],-1)}}}
 elsif($orient){my $c=[0,0,0];my $k=0; for my $t(@t){for(0..2){$c=vadd($c,$t->[$_]);$k++}} $c=vmul($c,1/$k); my $v=0; $v+=dot($t[$_][3],vsub($t[$_][0],$c)) for 0..$#t; if($v<0){for my $t(@t){@$t[1,2]=@$t[2,1];$t->[3]=vmul($t->[3],-1)}}}
 my %bb; for my $t(@t){my $b=$bb{$t->[4]}||=[[1e9,1e9,1e9],[-1e9,-1e9,-1e9]]; for my $q(0..2){for my $k(0..2){my $c=$t->[$q][$k]; $b->[0][$k]=$c if $c<$b->[0][$k]; $b->[1][$k]=$c if $c>$b->[1][$k]}}}
 my %v; for my $i(0..$#t){push @{$v{key($t[$i][$_])}},$i for 0..2} my $cc=cos($crease*3.14159/180); my @u=map{norm($_->[3])}@t;
 for my $i(0..$#t){my @n; for my $j(0..2){my $n=[0,0,0]; for my $k(@{$v{key($t[$i][$j])}}){$n=vadd($n,$t[$k][3]) if dot($u[$i],$u[$k])>=$cc} push @n,norm($n)}
  my $uv=uvs([@{$t[$i]}[0..2],undef,$t[$i][4],$u[$i]],\%bb); push @{$P{$part}},[@{$t[$i]}[0..2],[@n],$t[$i][4],$uv];
  push @{$P{$part}},[(map{mir($t[$i][$_])}0,2,1),[map{mir($n[$_])}0,2,1],$t[$i][4],[@{$uv}[0,2,1]]] if $o{mirror};}}
sub skin{my($m,$closed,@r)=@_; for my $i(0..$#r-1){my($a,$b)=@r[$i,$i+1]; my $n=@$a; for my $j(0..($closed?$n-1:$n-2)){my $k=($j+1)%$n; Q($a->[$j],$a->[$k],$b->[$k],$b->[$j],ref $m?$m->($i,$j):$m)}}}
sub cap{my($m,$r,$flip)=@_; my $c=[0,0,0]; $c=vadd($c,$_) for @$r; $c=vmul($c,1/@$r); for my $j(0..$#$r){my $k=($j+1)%@$r; $flip?T($c,$r->[$k],$r->[$j],$m):T($c,$r->[$j],$r->[$k],$m)}}
# a rounded cross-section at z: half width, bottom, top, squareness (2 = ellipse), centre x
sub sec{my($z,$w,$y0,$y1,$e,$n,$cx,$tilt)=@_; $e||=2.6;$n||=16;$cx||=0;$tilt||=0; my($cy,$h)=(($y0+$y1)/2,($y1-$y0)/2); [map{my $a=6.283185*($_+.5)/$n; my($s,$c)=(sin$a,cos$a); my $y=$h*($s<=>0)*abs($s)**(2/$e); [$cx+$w*($c<=>0)*abs($c)**(2/$e),$cy+$y,$z+$tilt*$y]}0..$n-1]}
sub loft{my($m,$crease,$o,@s)=@_; skin($m,1,@s); cap(ref $m?$m->(0,0):$m,$s[0],1); cap(ref $m?$m->($#s-1,0):$m,$s[-1],0); done($crease,'solid',%$o);}
sub tube{my($m,$rad,$sides,$o,@p)=@_; my @r; my $u; for my $i(0..$#p){my $d=norm(vsub($p[$i<$#p?$i+1:$i],$p[$i?$i-1:0])); if(!$u){$u=norm(cross($d,abs($d->[1])>.9?[1,0,0]:[0,1,0]))}else{$u=norm(vsub($u,vmul($d,dot($u,$d))))} my $v=cross($d,$u); my $R=ref $rad?$rad->[$i]:$rad;
  push @r,[map{my $a=6.283185*$_/$sides; vadd($p[$i],vadd(vmul($u,cos($a)*$R),vmul($v,sin($a)*$R)))}0..$sides-1]} skin($m,1,@r); cap($m,$r[0],1);cap($m,$r[-1],0); done(50,'solid',%$o);}
sub curve{my($n,@p)=@_; my @o; for my $i(0..$#p-1){my($a,$b,$c,$d)=($p[$i?$i-1:0],$p[$i],$p[$i+1],$p[$i+2>$#p?$#p:$i+2]); for my $k(0..$n-1){my $t=$k/$n; push @o,[map{.5*(2*$b->[$_]+($c->[$_]-$a->[$_])*$t+(2*$a->[$_]-5*$b->[$_]+4*$c->[$_]-$d->[$_])*$t*$t+(3*$b->[$_]-$a->[$_]-3*$c->[$_]+$d->[$_])*$t**3)}0..2]}} (@o,$p[-1])}
# spins a profile of [x, radius] around the X axis (or around an axis from a point along a direction)
sub lathe{my($m,$n,$crease,$o,$at,$axis,@pr)=@_; $axis=norm($axis); my $u=norm(cross($axis,abs($axis->[1])>.9?[0,0,1]:[0,1,0])); my $v=cross($axis,$u);
 my @r=map{my($x,$R)=@$_; [map{my $a=6.283185*$_/$n; vadd($at,vadd(vmul($axis,$x),vadd(vmul($u,cos($a)*$R),vmul($v,sin($a)*$R))))}0..$n-1]}@pr; skin($m,1,@r); my $f=ref $m?$m->(0,0):$m; my $l=ref $m?$m->($#r-1,0):$m; cap($f,$r[0],1) if $pr[0][1]>.5&&!$o->{open}; cap($l,$r[-1],0) if $pr[-1][1]>.5&&!$o->{open}; done($crease,'solid',%$o);}
sub ear{my(@p)=@_; my @i=0..$#p; my @o; my $ar=0; for(0..$#p){my($a,$b)=@p[$_,($_+1)%@p];$ar+=$a->[0]*$b->[1]-$b->[0]*$a->[1]} @i=reverse @i if $ar<0; my $c=sub{my($a,$b,$c)=@_;($b->[0]-$a->[0])*($c->[1]-$a->[1])-($b->[1]-$a->[1])*($c->[0]-$a->[0])};
 my $g=0; while(@i>3&&$g++<500){my $f=0; for my $k(0..$#i){my($a,$b,$d)=@i[$k-1,$k,($k+1)%@i]; next if $c->(@p[$a,$b,$d])<=0; my $bad=0; for my $q(@i){next if $q==$a||$q==$b||$q==$d; if($c->(@p[$a,$b,$q])>=0&&$c->(@p[$b,$d,$q])>=0&&$c->(@p[$d,$a,$q])>=0){$bad=1;last}} next if $bad; push @o,[$a,$b,$d]; splice @i,$k,1; $f=1; last} last unless $f} push @o,[@i] if @i==3; @o}
# a plate cut out of the side view: outline of [z, y], from x0 to x1 with a bevelled outer edge; outline points may give their own outer x
sub plate{my($m,$x0,$x1,$bev,$o,@p)=@_; my $n=@p; my $ar=0; for(0..$n-1){my($a,$b)=@p[$_,($_+1)%$n];$ar+=$a->[0]*$b->[1]-$b->[0]*$a->[1]} my $sg=$ar>0?1:-1; my @in; for my $i(0..$n-1){my($a,$b,$c)=@p[$i-1,$i,($i+1)%$n]; my @d1=($b->[0]-$a->[0],$b->[1]-$a->[1]); my @d2=($c->[0]-$b->[0],$c->[1]-$b->[1]); my $l1=sqrt($d1[0]**2+$d1[1]**2)||1; my $l2=sqrt($d2[0]**2+$d2[1]**2)||1; my @k=(-$d1[1]/$l1-$d2[1]/$l2,$d1[0]/$l1+$d2[0]/$l2); my $kk=$k[0]**2+$k[1]**2; $kk=.6 if $kk<.6; push @in,[$b->[0]+$k[0]*2/$kk*$bev*$sg,$b->[1]+$k[1]*2/$kk*$bev*$sg]}
 my $X=sub{my $i=shift; defined $p[$i][2]?$p[$i][2]:$x1}; my $s=$x1>$x0?1:-1; my @A=map{[$x0,$p[$_][1],$p[$_][0]]}0..$n-1; my @B=map{[$X->($_)-$bev*$s,$p[$_][1],$p[$_][0]]}0..$n-1; my @C=map{[$X->($_),$in[$_][1],$in[$_][0]]}0..$n-1; skin($m,1,\@A,\@B,\@C); for my $t(ear(@p)){my($a,$b,$c)=@$t; T(@C[$a,$b,$c],$m); T(@A[$a,$c,$b],$m)}
 my $c=[0,0,0]; $c=vadd($c,$_) for @A,@C; $c=vmul($c,1/(2*$n)); # faces of a plate: sort out each kind separately
 for my $t(@T){my $nx=norm($t->[3]); if(abs($nx->[0])>.93){my $out=($t->[0][0]+$t->[1][0]+$t->[2][0])/3>($x0+$x1)/2?1:-1; if($nx->[0]*$out<0){@$t[1,2]=@$t[2,1];$t->[3]=vmul($t->[3],-1)}}}
 { my @w=grep{abs(norm($_->[3])->[0])<=.93}@T; my $v=0; for my $t(@w){my $g=[map{($t->[0][$_]+$t->[1][$_]+$t->[2][$_])/3}0..2]; $v+=dot($t->[3],vsub($g,$c))} if($v<0){for my $t(@w){@$t[1,2]=@$t[2,1];$t->[3]=vmul($t->[3],-1)}} }
 done(32,undef,%$o);}
sub box{my($m,$x0,$x1,$y0,$y1,$z0,$z1,$o,$b)=@_; $b=defined$b?$b:3; my @s=map{my($z,$i)=@$_; my($a,$c,$d,$e)=($x0+$i,$x1-$i,$y0+$i,$y1-$i); my $f=$b; $f=0 if $i; [[$a+$b-$i,$d,$z],[$c-$b+$i,$d,$z],[$c,$d+$b-$i,$z],[$c,$e-$b+$i,$z],[$c-$b+$i,$e,$z],[$a+$b-$i,$e,$z],[$a,$e-$b+$i,$z],[$a,$d+$b-$i,$z]]}[$z0,$b],[$z0+$b,0],[$z1-$b,0],[$z1,$b]; skin($m,1,@s);cap($m,$s[0],1);cap($m,$s[-1],0);done(30,'solid',%{$o||{}});}
sub face{my($m,$dir,$o,@p)=@_; T($p[0],$p[$_],$p[$_+1],$m) for 1..$#p-1; for my $t(@T){if(dot($t->[3],$dir)<0){@$t[1,2]=@$t[2,1];$t->[3]=vmul($t->[3],-1)}} done(30,undef,%{$o||{}});}
sub at{my($t,$z)=@_; my @t=@$t; my $n=$#{$t[0]}; return [@{$t[0]}[1..$n]] if $z>=$t[0][0]; return [@{$t[-1]}[1..$n]] if $z<=$t[-1][0]; for my $i(0..$#t-1){my($b,$c)=@t[$i,$i+1]; next unless $z<=$b->[0]&&$z>=$c->[0]; my($a,$d)=($t[$i?$i-1:0],$t[$i+2>$#t?$#t:$i+2]); my $h=$c->[0]-$b->[0]; my $k=($z-$b->[0])/$h;
  return [map{my $q=$_; my $s=($c->[$q]-$b->[$q])/$h; my $m=sub{my($p,$r)=@_; my $w=$r->[0]-$p->[0]; $w?($r->[$q]-$p->[$q])/$w:$s}; my($m0,$m1)=($i?$m->($a,$c):$s,$i+2<=$#t?$m->($b,$d):$s); $_=($s==0||$_*$s<0)?0:abs($_)>2.5*abs($s)?2.5*$s:$_ for $m0,$m1; my($k2,$k3)=($k*$k,$k**3); (2*$k3-3*$k2+1)*$b->[$q]+($k3-2*$k2+$k)*$h*$m0+(3*$k2-2*$k3)*$c->[$q]+($k3-$k2)*$h*$m1}1..$n]}}
sub emit{my($outc)=@_; open my $o,'>',$outc or die; print $o "#include \"vehicle_models.h\"\n\n// Generated by tools/make_vehicle_models.pl. 10 units are 1 unit in the game. The front is +Z, and wheels turn around X.\n\n"; my $tot=0; my %used=(env=>1); my $body='';
 for my $p(sort keys %P){next if $p eq 'tmp'; my @t=sort{$a->[4] cmp $b->[4]}@{$P{$p}}; my(@v,@g,%i,@cur,@tr); my($mat,$tex,$mode)=('','',''); my $plain=$p=~/^(brake|glass)/;
  my $flush=sub{return unless @tr; my $b=@v; push @v,@cur; push @g,"gsSPVertex(&${p}_vtx[$b], ".@cur.", 0)"; while(@tr){my $a=shift@tr; if(@tr){my $c=shift@tr; push @g,"gsSP2Triangles($a, 0, $c, 0)"}else{push @g,"gsSP1Triangle($a, 0)"}} %i=();@cur=();};
  for my $t(@t){if($t->[4] ne $mat){$flush->();$mat=$t->[4]; my $m=$M{$mat}; unless($plain){my $x=$m->[2]||'env'; my $md=$m->[2]?($p=~/^glow/?'VEHICLE_UNLIT':'VEHICLE_TEXTURED'):($p=~/^glow/?'VEHICLE_PLAIN':'VEHICLE_SHINY'); push @g,"gsDPPipeSync()"; if($md ne $mode){push @g,"${md}_MODE";$mode=$md} if($x ne $tex&&$md ne 'VEHICLE_PLAIN'){$used{$x}=1;$tex=$x; my($w,$h,$px)=@{$X{$x}}; my($f,$z)=ref $px->[0]?('RGBA','16b'):('I','8b'); my $wr=$m->[2]&&$m->[3]?'G_TX_WRAP':'G_TX_CLAMP'; my %l=(16=>4,32=>5,64=>6); push @g,"gsDPLoadTextureBlock(${x}_tex, G_IM_FMT_$f, G_IM_SIZ_$z, $w, $h, 0, $wr, $wr, $l{$w}, $l{$h}, G_TX_NOLOD, G_TX_NOLOD)"}
    push @g,sprintf"gsDPSetPrimColor(0, 0, %d, %d, %d, %d)",@{$m->[0]},$m->[1];}}
   my $m=$M{$mat}; my($w,$h)=$m->[2]?@{$X{$m->[2]}}:(1,1); my @uv=map{[@$_]}@{$t->[5]}; if($m->[3]){for my $q(0,1){my $s=POSIX::floor($uv[0][$q]); $_->[$q]-=$s for @uv}}
   my @k=map{my $q=$_; join(', ',map{sprintf'%d',$_<0?$_-.5:$_+.5}@{$t->[$q]}).', '.sprintf('%d, %d, ',$uv[$q][0]*$w*32,$uv[$q][1]*$h*32).join(', ',map{sprintf'%d',$_*120}@{$t->[3][$q]}).', 255'}0..2; my %n=map{$_=>1}grep{!exists $i{$_}}@k; $flush->() if @cur+keys(%n)>32;
   for(@k){unless(exists $i{$_}){$i{$_}=@cur;push @cur,$_}} push @tr,join(', ',map{$i{$_}}@k);} $flush->(); push @g,"gsDPPipeSync()","VEHICLE_END_MODE" unless $plain; push @g,"gsSPEndDisplayList()";
  $body.=join '',"static Vtx ${p}_vtx[] = {\n",(map{"    VTX($_),\n"}@v),"};\n\nGfx ${p}_dl[] = {\n",(map{"    $_,\n"}@g),"};\n\n"; $tot+=@t; printf "%-12s %5d tris %5d verts\n",$p,scalar@t,scalar@v;}
 for my $n(sort keys %used){my($w,$h,$px)=@{$X{$n}}; my $c=ref $px->[0]; print $o "static ".($c?'u16':'u8')." ${n}_tex[] __attribute__((aligned(8))) = { // $w x $h\n"; my @q=map{$c?sprintf('0x%04X',(($_->[0]>>3)<<11)|(($_->[1]>>3)<<6)|(($_->[2]>>3)<<1)|1):sprintf('0x%02X',$_)}@$px; while(@q){print $o '    '.join(', ',splice(@q,0,16)).",\n"} print $o "};\n\n"}
 print $o $body; close $o; (my $hf=$outc)=~s/\.c$/.h/; open $o,'>',$hf; print $o <<'H'; print $o (map{"extern Gfx ${_}_dl[];\n"}grep{$_ ne 'tmp'}sort keys %P),"\n#endif\n"; close $o; print "total $tot tris\n";}
#ifndef VEHICLE_MODELS_H
#define VEHICLE_MODELS_H

#include "global.h"

// Paint and metal mirror the sky: the primitive colour's alpha says how much.
#define VEHICLE_SHINY_MODE                                                                                   \
    gsSPSetGeometryMode(G_TEXTURE_GEN | G_LIGHTING), gsSPTexture(0x07C0, 0x07C0, 0, G_TX_RENDERTILE, G_ON),    \
        gsDPSetCombineLERP(TEXEL0, 0, PRIMITIVE_ALPHA, 0, 0, 0, 0, 1, PRIMITIVE, 0, SHADE, COMBINED, 0, 0, 0, 1)
#define VEHICLE_TEXTURED_MODE                                                                                 \
    gsSPClearGeometryMode(G_TEXTURE_GEN), gsSPTexture(0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON),               \
        gsDPSetCombineLERP(TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, 1, COMBINED, 0, SHADE, 0, 0, 0, 0, 1)
#define VEHICLE_UNLIT_MODE                                                                                    \
    gsSPClearGeometryMode(G_TEXTURE_GEN), gsSPTexture(0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON),               \
        gsDPSetCombineLERP(TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, 1, 0, 0, 0, COMBINED, 0, 0, 0, 1)
#define VEHICLE_PLAIN_MODE gsDPSetCombineLERP(0, 0, 0, PRIMITIVE, 0, 0, 0, 1, 0, 0, 0, COMBINED, 0, 0, 0, 1)
#define VEHICLE_END_MODE \
    gsSPClearGeometryMode(G_TEXTURE_GEN), gsSPTexture(0, 0, 0, G_TX_RENDERTILE, G_OFF)

H
#### preview, shaded the way the game will ####
my($W,$H,$TW,$TH,$img);
sub sheet{my($w,$h,$c,$r)=@_; ($W,$H,$TW,$TH)=($w,$h,$w*$c,$h*$r); $img="\0"x($TW*$TH*3)}
sub tx{my($n,$u,$v)=@_; my($w,$h,$p)=@{$X{$n}}; $_-=POSIX::floor($_) for $u,$v; $p->[int($v*($h-.01))*$w+int($u*($w-.01))]}
sub put{my($scene,$dist,$ty,$cx,$cyy,$yaw,$pit,$zoom)=@_; $zoom||=620; my($ox,$oy)=($cx*$W,$cyy*$H); my @zb=(1e9)x($W*$H); my @px=(pack('C3',120,150,175))x($W*$H); my($cy,$sy,$cp,$sp)=(cos$yaw,sin$yaw,cos$pit,sin$pit); my $L=norm([.45,.75,.48]);
 for my $t(@$scene){my @s; my $mt=$M{$t->[4]}; my @col; for my $q(0..2){my($x,$y,$z)=@{$t->[$q]}; $y-=$ty; my $a=$x*$cy-$z*$sy; my $b=$x*$sy+$z*$cy; my $yy=$y*$cp-$b*$sp; my $d=$dist-($b*$cp+$y*$sp); return if 0; $d=1 if $d<1; push @s,[$W/2+$a*$zoom/$d,$H/2-$yy*$zoom/$d,$d];
   my $n=$t->[3][$q]; my $l=dot($n,$L);$l=0 if $l<0; my $sh=.42+.58*$l; $sh=1 if $t->[4]=~/glow|brake|lamp/; my $up=$n->[1]*$cp-($n->[0]*$sy+$n->[2]*$cy)*$sp; push @col,[$sh,$up];}
  my($x0,$x1)=(sort{$a<=>$b}map{$_->[0]}@s)[0,2]; my($y0,$y1)=(sort{$a<=>$b}map{$_->[1]}@s)[0,2]; $x0=0 if$x0<0;$y0=0 if$y0<0;$x1=$W-1 if$x1>$W-1;$y1=$H-1 if$y1>$H-1; my($A,$B,$C)=@s; my $ar=($B->[0]-$A->[0])*($C->[1]-$A->[1])-($C->[0]-$A->[0])*($B->[1]-$A->[1]); next if abs($ar)<.01; my $tr=$t->[4] eq 'glass';
  for my $y(int$y0..int$y1){for my $x(int$x0..int$x1){my $u=(($B->[0]-$x)*($C->[1]-$y)-($C->[0]-$x)*($B->[1]-$y))/$ar; next if$u<0; my $v=(($C->[0]-$x)*($A->[1]-$y)-($A->[0]-$x)*($C->[1]-$y))/$ar; next if$v<0||$u+$v>1; my $w=1-$u-$v; my $d=$u*$A->[2]+$v*$B->[2]+$w*$C->[2]; my $k=$y*$W+$x; next if$d>=$zb[$k]; next if $tr&&(($x+$y)&1); my $sh=$u*$col[0][0]+$v*$col[1][0]+$w*$col[2][0]; my $e=$mt->[1]?tx('env',.5,.5-.5*($u*$col[0][1]+$v*$col[1][1]+$w*$col[2][1]))/255*$mt->[1]:0; my @tc=(1,1,1); if($mt->[2]){my $U=$t->[5]; my $c=tx($mt->[2],$u*$U->[0][0]+$v*$U->[1][0]+$w*$U->[2][0],$u*$U->[0][1]+$v*$U->[1][1]+$w*$U->[2][1]); @tc=ref $c?map{$_/255}@$c:(($c/255)x3)} $zb[$k]=$d; $px[$k]=pack('C3',map{my $q=$mt->[0][$_]*$tc[$_]*$sh+$e;$q>255?255:$q}0..2);}}}
 for my $y(0..$H-1){substr($img,(($oy+$y)*$TW+$ox)*3,$W*3)=join('',@px[$y*$W..$y*$W+$W-1])}}
sub place{my($p,$x,$y,$z)=@_; map{my $t=$_;[(map{[$t->[$_][0]+$x,$t->[$_][1]+$y,$t->[$_][2]+$z]}0..2),$t->[3],$t->[4],$t->[5]]}@{$P{$p}}}
sub raw{$img} sub setimg{$img=$_[0]}
sub save{my $f=shift; my $ch=sub{my($t,$d)=@_; pack('N',length$d).$t.$d.pack('N',crc32($t.$d))}; my $raw=join('',map{"\0".substr($img,$_*$TW*3,$TW*3)}0..$TH-1); open my $q,'>:raw',$f or die; print $q "\x89PNG\r\n\x1a\n".$ch->('IHDR',pack('NNCCCCC',$TW,$TH,8,2,0,0,0)).$ch->('IDAT',compress($raw)).$ch->('IEND','');}
# Small textures in the style of the console, all made from formulas. Values 0-255; colour ones are [r,g,b].
our(%X); srand(64); my @R=map{rand}0..4095; sub rn{$R[($_[0]*57+$_[1]*131+($_[2]||0)*977)&4095]}
sub mk{my($n,$w,$h,$f)=@_; my @p; for my $y(0..$h-1){for my $x(0..$w-1){my $v=$f->($x,$y); push @p,ref $v?[map{int($_<0?0:$_>255?255:$_)}@$v]:int($v<0?0:$v>255?255:$v)}} $X{$n}=[$w,$h,\@p];}
sub mixn{my($x,$y,$s,$w)=@_; my($a,$b)=(int($x/$s),int($y/$s)); my($u,$v)=($x/$s-$a,$y/$s-$b); my $m=$w/$s; my $g=sub{rn($_[0]%$m,$_[1]%$m,$s)}; ($g->($a,$b)*(1-$u)+$g->($a+1,$b)*$u)*(1-$v)+($g->($a,$b+1)*(1-$u)+$g->($a+1,$b+1)*$u)*$v}
mk('env',32,32,sub{my($x,$y)=@_; my $u=1-$y/15.5; my $h=8*exp(-(($x-10)/7)**2); my $v=$u>.3?70+150*(($u-.3)/.7)**.8+$h:$u>-.05?20+50*($u+.05)/.35:14+34*(-$u); $v});
mk('grain',32,32,sub{my($x,$y)=@_; 206+22*mixn($x,$y,8,32)+18*rn($x,$y)+8*mixn($x,$y,4,32)});
mk('seat',32,32,sub{my($x,$y)=@_; my $o=(int($y/4)&1)*2; my $d=(($x+$o)%4-1.5)**2+($y%4-1.5)**2; 175+30*mixn($x,$y,8,32)-($d<1?48:0)+16*rn($x,$y)});
mk('rubber',32,32,sub{my($x,$y)=@_; 180+30*mixn($x,$y,8,32)+40*rn($x,$y)});
mk('mesh',16,16,sub{my($x,$y)=@_; my $o=(int($y/8)&1)*4; my $a=abs((($x+$o)%8)-3.5); my $b=abs(($y%8)-3.5); ($a*.87+$b*.5>3.1||$b>3.2)?255:40});
mk('carbon',16,16,sub{my($x,$y)=@_; my $c=((int($x/4)+int($y/4))&1); my $k=$c?($x%4)/3:($y%4)/3; 120+90*$k+12*rn($x,$y)});
mk('fins',16,32,sub{my($x,$y)=@_; my $k=$y%8; $k<4?235-8*$k:$k<5?120:55+20*rn($x,$y)});
mk('metal',32,32,sub{my($x,$y)=@_; 190+36*rn(0,$y)+22*mixn($x,$y,8,32)+8*rn($x,$y)});
mk('leather',32,32,sub{my($x,$y)=@_; my $s=($x==15||$x==16)?-60:(($x==12||$x==19)&&$y%4<2)?70:0; 185+$s+30*mixn($x,$y,4,32)+14*rn($x,$y)});
mk('disc',64,64,sub{my($x,$y)=@_; my($a,$b)=($x-31.5,$y-31.5); my $r=sqrt($a*$a+$b*$b); my $t=atan2($b,$a); my $v=200+22*sin($r*3)+30*cos(2*$t); for my $k(0..11){my $q=6.28319*$k/12; for my $e(0,1){my $rr=20.5+$e*6.5; my $qq=$q+$e*.26; my $d=sqrt(($a-cos($qq)*$rr)**2+($b-sin($qq)*$rr)**2); $v=40 if $d<1.6}} $v});
mk('clutch',32,32,sub{my($x,$y)=@_; my($a,$b)=($x-15.5,$y-15.5); my $r=sqrt($a*$a+$b*$b); my $v=165+3*(16-$y)+18*rn($x,$y); $v=80 if $r>13&&$r<14.2; $v=255 if $r>=14.2&&$r<15.5; $v=75 if abs($b)<3&&$r<9.5&&$r>8; $v+=50 if abs($b)<2.4&&abs($a)<8; $v});
mk('lamp',32,32,sub{my($x,$y)=@_; my $a=abs($x-15.5); return [70,150,225] if $y>=2&&$y<5&&$a<13; return [10,12,16] if $a>14.5||$y<2||$y>29; my $rib=($x%5==0)?.5:1; my $row=$y<17?1:.55; my $c=(70+185*exp(-(($a-7)/6)**2-(($y-12)/5)**2)+60*exp(-(($y-23)/3)**2))*$rib*$row; $c=255 if $c>255; [$c*.94,$c*.98,$c]});
mk('lamp2',32,16,sub{my($x,$y)=@_; my $a=abs($x-15.5); return [60,135,210] if $y>=1&&$y<2&&$a<14; return [10,12,16] if $a>15||$y<1; my $rib=($x%6==0)?.6:1; my $c=(60+170*exp(-($a/8)**2-(($y-6)/4)**2))*$rib; [$c*.94,$c*.98,$c]});
mk('pad',32,16,sub{my($x,$y)=@_; my $s=($x>4&&$x<27&&$y>3&&$y<12); my $e=$s&&($x==5||$x==26||$y==4||$y==11); return [235,180,20] if $e; if($s){my $k=($x+$y)%8; return $k<3&&$y>5&&$y<10?[240,240,235]:[30,30,32]} my $g=26+14*rn($x,$y)+($y<3?26:0); [$g,$g,$g+2]});
mk('plate',32,16,sub{my($x,$y)=@_; return [30,40,110] if $x<4; my $e=$x==4||$x>30||$y<1||$y>14; return [150,20,20] if $e; my $k=int(($x-6)/4); my $on=$y>3&&$y<12&&($x-6)%4!=3&&$x>5&&$x<30&&$k!=2&&(($x-6)%4==0||$y==4||$y==11||($y==7&&$k&1)); $on?[150,24,24]:[232,230,220]});
mk('dash',32,16,sub{my($x,$y)=@_; my $e=$x<2||$x>29||$y<2||$y>13; return [20,20,22] if $e; my $on=(($x-8)%6<4&&$x>7&&$x<26&&$y>4&&$y<11&&(($x-8)%6==0||($x-8)%6==3||$y==5||$y==10||$y==7))||($y==12&&$x<22); $on?[30,36,30]:[150,170,150]});
mk('tail',32,16,sub{my($x,$y)=@_; my $c=150+105*exp(-((($x%8)-3.5)/2)**2-((($y%8)-3.5)/2)**2); $c});
mk('lampA',64,32,sub{my($x,$y)=@_; my $a=abs($x-31.5)/31.5*25.5; my $h=257-($y+.5)/32*22.5; my $w=$h>249?20+(257-$h)*5.5/8:$h>241?25.5-(249-$h)/8:24.5-(241-$h)*7/6.5; my $e=$w-$a; my $b=$h-234.5; return [10,12,16] if $e<.7||$b<.7||$h>256.2; return [70,165,245] if ($e<3&&$h<251)||$b<3; my $c=abs($a-9.5); my $q=abs($h-247.5); return [40,46,56] if $a<1.4||$c>8.2||$q>7.2; my $g=70+185*exp(-($c/4.5)**2-($q/3.8)**2); $g*=.72 if int($a*1.6)%4==0; [$g*.95,$g*.98,$g]});
mk('lampB',32,32,sub{my($x,$y)=@_; my $a=abs($x-15.5)/15.5*20; my $h=228-($y+.5)/32*20; my $w=$h>222.5?19+(228-$h)/5.5:20-(222.5-$h)*9.5/14.5; my $e=$w-$a; return [10,12,16] if $e<.8||$h<209||$h>227.4; return [60,140,215] if $h>225.6; my $g=(46+190*exp(-($a/7)**2-(($h-219)/4)**2))*(int($a)%5==4?.65:1); $g=$h<212?34:$g; [$g*.94,$g*.98,$g]});
mk('sticker',32,16,sub{my($x,$y)=@_; my $k=sub{$_[0]?[26,26,28]:[236,234,226]}; return $k->(1) if $x<1||$x>30||$y<1||$y>14; return $k->((int($x/2)+int($y/2))&1) if $y<4||$y>11; return $k->(0) if $y<5||$y>10; $k->($x>4&&$x<27&&(($x-5)%6<3||(($x-5)%6<5&&($y==5||$y==10))))});
{
# Honda Grom SF (MSX125SF, 2016-2020), measured from a photo of its right side. Left is +X, 330 units per metre.
our(%P,$part); my($FZ,$RZ,$FR,$RR)=(198,-198,78,79); my $mi={mirror=>1}; my $no={};
my $Z=sub{-198+($_[0]-575)*.4084}; my $Y=sub{(1172+($_[0]-575)*.034-$_[1])*.41}; my $c=sub{my($x,$y,@w)=@_; [$Z->($x),$Y->($x,$y),@w]}; my $q=sub{my($x,$y,$w)=@_; [$w,$Y->($x,$y),$Z->($x)]}; # photo to model
my $bolt=sub{my($x,$y,$w)=@_; lathe('steel',8,30,$mi,$q->($x,$y,$w-1),[1,0,0],[0,4],[2.5,4],[3.5,2.5],[3.5,0])};
my $cal=sub{my($z,$y,$x,$an)=@_; my $w=sub{my($u,$v)=@_; [$z+$u*cos($an)-$v*sin($an),$y+$u*sin($an)+$v*cos$an]}; my $h=sub{my($u,$v,$X)=@_; my $p=$w->($u,$v); [$X,$p->[1],$p->[0]]};
 plate('red',$x+12,$x,2,$no,map{$w->(@$_)}[-9,17],[5,19],[9,11],[7,3],[10,-3],[8,-12],[3,-18],[-8,-16],[-12,-8],[-9,0],[-12,8]); plate('dark',$x+22,$x+10,1,$no,map{$w->(@$_)}[-2,13],[9,13],[9,-13],[-2,-13]);
 for(8,-8){lathe('red',14,30,$no,$h->(-1,$_,$x+2),[-1,0,0],[0,7],[5,6.5],[6.5,4.5],[6.5,0]); lathe('steel',6,30,$no,$h->(-1,$_,$x-4),[-1,0,0],[0,2.4],[1.4,2.4],[1.4,0])} lathe('alu',6,30,$no,$h->($_->[0],$_->[1],$x+1),[-1,0,0],[0,2.6],[2.4,2.6],[2.4,0]) for [-7,14],[-6,-13]; tube('steel',2,6,$no,$h->(4,-1,$x),$h->(4,-1,$x-4)); };
$part='body_bike';
# engine
loft('engine',35,$no,map{my($x,$w,$a,$b)=@$_; sec($Z->($x),$w,$Y->($x,$b),$Y->($x,$a),3.4,14)}[950,30,840,960],[965,42,812,980],[1110,43,808,985],[1145,34,830,965]);
lathe('clutch',22,30,$no,$q->(1085,918,-40),[-1,0,0],[0,25],[11,24],[14,21],[14,0]) if $D!~/C/; 
for my $k(0..5){my $z=$Z->(1146)+$k*7; loft('fins',25,$no,sec($z,$k%2?24:30,$k%2?96:90,$k%2?138:144,4.5,12),sec($z+5,$k%2?24:30,$k%2?96:90,$k%2?138:144,4.5,12))} loft('engine',30,$no,sec($Z->(1236),29,90,144,4,12),sec($Z->(1268),28,91,143,4,12),sec($Z->(1284),20,98,136,3,12)); lathe('alu',12,30,$no,$q->(1115,835,-24),[-1,0,0],[0,9],[8,9],[10,6],[10,0]) if $D!~/C/;
if($D=~/C/){ my $nt=sub{my($x,$y,$w,$r)=@_; lathe('steel',6,30,$no,$q->($x,$y,-$w+1),[-1,0,0],[0,$r],[1+$r*.6,$r],[1.6+$r*.6,$r*.7],[1.6+$r*.6,0])};
 plate('engine',-36,-47,3,$no,$c->(953,872),$c->(985,846),$c->(1040,836),$c->(1098,844),$c->(1140,872),$c->(1152,925),$c->(1132,972),$c->(1080,992),$c->(1000,988),$c->(960,965),$c->(948,920)); $nt->(@$_,46,2.6) for [968,876],[1038,845],[1098,852],[1143,900],[1138,958],[1070,984],[985,978];
 lathe('cover',26,30,$no,$q->(1087,920,-46),[-1,0,0],[0,25],[4,25],[5,23],[8,23],[10,20],[10,0]); for my $k(0..2){my $a=1.1+$k*2.094; my $f=sub{my($r,$o,$w)=@_; my $p=$q->(1087,920,-$w); [$p->[0],$p->[1]+$r*sin($a+$o),$p->[2]+$r*cos($a+$o)]}; tube('engine',2,5,$no,$f->(19,0,55),$f->(23.5,0,53.5)); $nt->(1087+cos($a+.5)*56,920-sin($a+.5)*56,50,2)}
 face('frame',[-1,0,0],$no,map{my($u,$v)=@$_; my $p=$q->(1087,920,-56.5); [$p->[0],$p->[1]+$v,$p->[2]+$u]}[$_*4.4-1.4,-2.2],[$_*4.4+1.4,-2.2],[$_*4.4+1.4,2.2],[$_*4.4-1.4,2.2]) for -2..2;
 lathe('cover',14,30,$no,$q->(975,935,-44),[-1,0,0],[0,9],[5,9],[7,7],[7,0]); lathe('alu',14,30,$no,$q->(1112,826,-22),[-1,0,0],[0,11],[14,11],[16,8],[16,3],[18,3],[18,0]);
 plate('engine',-24,-34,2,$no,$c->(1242,850),$c->(1278,858),$c->(1282,930),$c->(1240,940)); $nt->(1250,860,33,2.4); $nt->(1272,922,33,2.4); lathe('dark',10,30,$no,$q->(1258,895,-32),[-1,0,.35],[0,5],[9,5],[10,3.5],[10,0]); tube('dark',2,6,$no,curve(4,$q->(1258,895,-41),$q->(1225,880,-46),$q->(1190,850,-42),$q->(1165,800,-30))); }

tube('matte',3,6,$no,curve(3,$q->(1130,800,-28),$q->(1165,850,-36),$q->(1200,905,-36),$q->(1225,890,-30))); loft('matte',35,$no,sec($Z->(1000),30,150,196,4,12),sec($Z->(1100),34,150,200,4,12),sec($Z->(1230),32,152,210,4,12)); tube('matte',7,8,$no,[0,150,40],[0,175,52],[0,205,46]);
# frame, swingarm, shock, chain
tube('matte',12,10,$no,curve(3,[0,274,112],[0,258,70],[0,222,0],[0,190,-60],[0,122,-66])); tube('matte',7,8,$mi,$q->(930,790,20),$q->(760,640,26),$q->(620,560,20)); lathe('matte',12,40,$no,[0,246,130],[0,.927,-.375],[0,16],[38,16]);
rside(-1,sub{plate('gloss',28,40,2,$mi,$c->(500,1008),$c->(502,1030),$c->(700,1000),$c->(920,975),$c->(925,935),$c->(700,962))}); loft('matte',35,$no,sec($Z->(760),36,82,104,3.4,10),sec($Z->(830),36,86,112,3.4,10)); rside(-1,sub{lathe('alu',6,30,$mi,$q->(545,1014,39),[1,0,0],[0,7],[5,7],[5,0])});
# hugger, rear caliper
{my @s=(map{my($x,$t,$w)=@$_; [$Y->($x,$t),$Z->($x),$w]}[572,760,7],[620,772,19],[690,795,25],[760,822,26],[800,845,24]); skin('arm',0,map{my($y,$z,$w)=@$_; [[-$w,$y-13,$z+2],[-$w,$y-3,$z],[0,$y+2,$z],[$w,$y-3,$z],[$w,$y-13,$z+2]]}@s); done(35,[0,60,-150]);}
rside(-1,sub{plate('gray2',26,33,2,$mi,$c->(690,850),$c->(665,880),$c->(690,945),$c->(735,935),$c->(745,870))}); if($D=~/B/){$cal->($Z->(588),$Y->(588,928),-44,.5)}else{plate('red',-46,-32,3,$no,$c->(545,945),$c->(560,900),$c->(590,895),$c->(625,920),$c->(615,955),$c->(565,965))}
# exhaust: header under the engine into a short black muffler
tube($D=~/E/?'header':'bronze',7.5,10,$no,curve(4,$q->(1215,965,-8),$q->(1218,1000,-16),$q->(1180,1006,-30),$q->(1090,1010,-40),$q->(1000,1042,-46),$q->(945,1052,-52))); tube('black',[8.5,11,16,19,20,20,17],16,$no,map{$q->(@$_)}[955,1052,-52],[925,1046,-54],[860,1018,-60],[790,984,-64],[740,960,-67],[712,948,-68],[704,944,-68]); tube('dark',12,12,$no,$q->(706,945,-68),$q->(698,942,-68)); if($D!~/E/){face('pad',[-1,0,0],$no,map{my($x,$y)=@$_; [-85+abs($y-972)*.06,$Y->($x,$y),$Z->($x)]}[765,942],[826,968],[806,996],[742,964])}
if($D=~/E/){my @a=map{[$q->(@{$_}[0,1,2]),$_->[3]]}([955,1052,-52,8.5],[925,1046,-54,11],[860,1018,-60,16],[790,984,-64,19],[740,960,-67,20],[712,948,-68,20]); my $p=sub{my $t=shift; my $i=int$t; $i=4 if $i>4; my $k=$t-$i; [lerp($a[$i][0],$a[$i+1][0],$k),$a[$i][1]+($a[$i+1][1]-$a[$i][1])*$k]}; my $ring=sub{my($m,$R,$a,$b)=@_; my($u,$v)=($p->($a),$p->($b)); tube($m,[$u->[1]+$R,$v->[1]+$R],16,$no,$u->[0],$v->[0])}; $ring->('steel',.9,.75,1.0); $ring->('gloss',1.2,4.55,5); # the sticker is wrapped around the can
 {my $n0=@{$P{$part}}; my %uv; my @g; for my $i(0..6){my($c0,$R)=@{$p->(2.25+$i*.25)}; my $ax=norm(vsub($a[4][0],$a[2][0])); my $up=norm(vsub([0,1,0],vmul($ax,$ax->[1]))); my $o=cross($up,$ax); $o=vmul($o,-1) if $o->[0]>0; push @g,[map{my $j=$_; my $t=-.62+$j*.31+.12; my $pt=vadd($c0,vadd(vmul($o,cos($t)*($R+.7)),vmul($up,sin($t)*($R+.7)))); $uv{key($pt)}=[$i/6,1-$j/4]; $pt}0..4]} skin('sticker',0,@g); my $cc=$p->(3)->[0]; done(60,[@$cc],%$no); for my $t(@{$P{$part}}[$n0..$#{$P{$part}}]){$t->[5]=[map{$uv{key($t->[$_])}||[0,0]}0..2]}}
 tube('alu',4,6,$no,$q->(782,925,-52),$q->(778,958,-60)); lathe('steel',8,30,$no,$q->(782,925,-50),[-1,0,0],[0,5],[5,5],[5,0]);}
# rearsets in bare aluminium
my $rear=sub{plate('alu',46,53,2,$mi,$c->(702,820),$c->(716,819),$c->(752,868),$c->(850,892),$c->(905,878),$c->(955,858),$c->(938,900),$c->(944,968),$c->(975,975),$c->(972,1008),$c->(905,1006),$c->(886,952),$c->(772,908),$c->(728,888)); for(['alu',752,880,96],['black',950,881,98]){my($m,$x,$y,$w)=@$_; tube($m,[5,6,6],8,$mi,$q->($x,$y,50),$q->($x,$y,66),$q->($x,$y,$w))} $bolt->(915,918,54); $bolt->(782,910,54); $bolt->(916,1000,54); }; rside(-1,$rear);
if($D=~/D/){ plate('dark',50,53.4,.4,$mi,$c->(872,898),$c->(922,882),$c->(914,900),$c->(888,908)); plate('dark',50,53.4,.4,$mi,$c->(715,832),$c->(722,834),$c->(730,848),$c->(722,850)); plate('dark',50,53.4,.4,$mi,$c->(728,854),$c->(735,853),$c->(742,868),$c->(734,872)); plate('dark',50,53.4,.4,$mi,$c->(790,892),$c->(842,902),$c->(838,910),$c->(795,900)); plate('dark',50,53.4,.4,$mi,$c->(915,942),$c->(926,940),$c->(930,976),$c->(918,976));
 for(['alu',752,880,5.4,7.2],['black',950,881,5.6,7.6]){my($m,$x,$y,$a,$b)=@$_; for my $k(0..5){my $X=67+$k*5; lathe($m,8,30,$mi,$q->($x,$y,$X),[1,0,0],[0,$a],[.6,$b],[3,$b],[3.6,$a])} lathe($m,8,30,$mi,$q->($x,$y,96),[1,0,0],[0,$b],[1.5,$b],[2.5,$a],[2.5,0])}
 lathe('steel',10,30,$mi,$q->(948,990,50),[1,0,0],[0,6],[10,6],[10,0]); tube('alu',3.2,6,$no,curve(2,[58,88,-46],[61,86,-22],[61,89,6],[60,94,20])); tube('black',[3.6,4.8,4.8,3.6],8,$no,[58,94,20],[61,94,20],[78,94,20],[80,94,20]); tube('alu',3.4,6,$no,curve(2,[-58,88,-46],[-66,80,-20],[-68,80,8],[-64,84,22])); box('alu',-82,-62,81,87,17,29,$no,2); }
# tank: broad flat shoulders and a ridge on each side
{my @k=([1035,28,540,600],[1060,36,524,606],[1100,42,505,612],[1150,45,497,604],[1205,46,503,592],[1260,44,525,590],[1300,36,545,600],[1322,26,562,606]); skin('tank',0,map{my($x,$w,$t,$b)=@$_; my($z,$y1,$y0)=($Z->($x),$Y->($x,$t),$Y->($x,$b)); my $h=$y1-$y0; [[0,$y1,$z],[$w*.42,$y1-1,$z],[$w*.66,$y1-$h*.16,$z],[$w,$y1-$h*.55,$z],[$w+1,$y0,$z],[$w-6,$y0-8,$z]]}@k); done(17,[0,225,40],mirror=>1); my $f=$k[-1]; my $z=$Z->($f->[0]); skin('black',0,[[0,$Y->(1322,562),$z],[26,$Y->(1322,590),$z],[27,$Y->(1322,606),$z]],[[0,232,$z+2],[22,230,$z+2],[24,226,$z+2]]); done(30,[0,250,0],mirror=>1);}
plate('tank',30,46,4,$mi,$c->(1046,560,40),$c->(1100,600,46),$c->(1118,612,47),$c->(1086,650,46),$c->(952,672,40),$c->(944,655,37),$c->(1000,612,36)); lathe('gloss',16,30,$no,[0,$Y->(1180,502),$Z->(1180)],[0,1,0],[0,16],[4,16],[6,13],[6,0]);
# dark band and wings that reach around the fork
plate('black',34,54,3,$mi,$c->(1086,650,48),$c->(1120,612,49),$c->(1212,582,50),$c->(1296,560,49),$c->(1368,598,54),$c->(1402,668,60),$c->(1290,626,56),$c->(1206,608,52),$c->(1122,634,49));
# shroud with the hexagonal inset, and the panel that runs back to the tail
plate('gray',36,58,4,$mi,$c->(988,682,45),$c->(1120,634,51),$c->(1208,606,54),$c->(1290,626,59),$c->(1404,670,64),$c->(1440,772,61),$c->(1336,818,58),$c->(1250,778,55),$c->(1192,748,51),$c->(1100,752,48));
plate('gray',30,46,3,$mi,$c->(752,632,30),$c->(985,681,45),$c->(1100,752,48),$c->(1062,756,48),$c->(1030,764,47),$c->(998,818,43),$c->(940,822,40),$c->(850,722,35));
plate('black',52,66,2.5,$mi,$c->(1240,662,59),$c->(1300,646,62),$c->(1398,692,67),$c->(1430,764,64),$c->(1336,804,61),$c->(1256,764,58)); plate('dark',56,63.5,1,$mi,$c->(1268,680,61),$c->(1290,680,63),$c->(1294,742,62.5),$c->(1276,750,61)); $bolt->(1400,750,65); $bolt->(1332,778,62);
rside(1,sub{plate('black',36,46.5,3,$mi,$c->(860,702,38),$c->(905,692,42),$c->(1002,728,49),$c->(985,746,48),$c->(905,750,43))}); rside(-1,sub{plate('seat',36,46,2,$mi,$c->(860,702,38),$c->(905,692,42),$c->(1002,728,49),$c->(985,746,48),$c->(905,750,43))}); plate('black',30,49,3,$mi,$c->(1000,816),$c->(1032,766),$c->(1190,752),$c->(1290,800),$c->(1334,818),$c->(1290,838),$c->(1180,786),$c->(1060,790)); $bolt->(953,803,42); lathe('alu',12,30,$no,$q->(938,722,45),[1,0,0],[0,5],[2,4.5],[2,2.5],[1,2],[1,0]);
# seat: low scoop, strap, raised pillion part
loft('seat',38,$no,map{my($x,$w,$t,$b,$e)=@$_; sec($Z->($x),$w,$Y->($x,$b),$Y->($x,$t),$e,18)}[1046,17,552,592,3],[1020,28,556,624,3.2],[960,38,566,650,3.4],[900,42,562,650,3.6],[850,43,547,622,3.6],[800,42,524,590,3.6],[765,40,500,560,3.4],[738,38,484,536,3.4],[700,36,474,522,3.4],[640,31,461,506,3.2],[590,25,450,496,3],[566,18,456,490,2.8]); loft('black',30,$no,map{my($x,$w,$t,$b)=@$_; sec($Z->($x),$w,$Y->($x,$b),$Y->($x,$t),3.4,18)}[744,40.5,484,540],[716,38.5,476,527]);
# tail
plate('gray2',24,42,4,$mi,$c->(532,466,20),$c->(566,472,25),$c->(592,502,32),$c->(735,536,41),$c->(800,600,44),$c->(906,660,43),$c->(752,632,40),$c->(700,606,36),$c->(642,566,31),$c->(568,524,22)); loft('black',35,$no,map{my($x,$w,$t,$b)=@$_; sec($Z->($x),$w,$Y->($x,$b),$Y->($x,$t),4,12)}[860,30,610,650],[740,30,530,604],[620,22,498,552],[545,15,474,512]);
plate('black',-8,8,1,$no,$c->(640,556),$c->(560,540),$c->(440,606),$c->(446,614),$c->(570,576),$c->(640,584)); face('plate',[0,.5,-1],$no,map{my($x,$y,$w)=@$_; [$w,$Y->($x,$y)+3,$Z->($x)]}[548,544,-34],[548,544,34],[436,604,34],[436,604,-34]); face('black',[0,-1,.5],$no,map{my($x,$y,$w)=@$_; [$w,$Y->($x,$y)+1,$Z->($x)+1]}[548,544,-34],[548,544,34],[436,604,34],[436,604,-34]); tube('black',3,6,$mi,$q->(590,560,8),$q->(585,556,38)); loft('gloss',40,$mi,sec($Z->(594),9,$Y->(594,562),$Y->(594,550),2.4,10,46),sec($Z->(560),8,$Y->(560,560),$Y->(560,550),2.4,10,46));
# the chain side (left), from a photo of that side
{ my $C=$ENV{C}||3; my $spr=$C==1||$C==3?"coil":"coil2"; my $cov=$C==2?'red':'arm';
 my $pt=sub{my($z,$y,$x)=@_;[$x,$y,$z]};
 my $nut=sub{my($z,$y,$x,$r,$m)=@_; lathe($m||'steel',6,30,$no,[$x-1,$y,$z],[1,0,0],[0,$r],[1+$r*.6,$r],[1.6+$r*.6,$r*.7],[1.6+$r*.6,0])};
 # generator cover: a stepped drum with a plug in the middle, screws around it
 lathe('engine',26,30,$no,[34,112,2],[1,0,0],[0,31],[9,31],[11,29],[11,28]); lathe('cover',26,30,$no,[34,112,2],[1,0,0],[10,28],[17,26.5],[20,23],[20.5,13],[18,12],[18,7.5],[20,6.5],[20,0]);
 $nut->(2+30*cos($_),112+30*sin($_),44,2.6) for .5,1.5,2.6,3.7,4.7,5.7;
 for my $k(-1..1){my $a=2.2+$k*.5; tube('cover',1.3,4,$no,[53.6,112+14*sin$a,2+14*cos$a],[52.6,112+23*sin$a,2+23*cos$a])}
 # starter motor on top, breather, screws on the cylinder
 loft('cover',30,$no,sec(-14,9,140,158,2,12,34),sec(-10,10,139,159,2,12,34),sec(24,10,139,159,2,12,34),sec(28,8,141,157,2,12,34)); $nut->(-6,150,43,2.6); $nut->(20,150,43,2.6); $nut->($_->[0],$_->[1],29,2.8) for [80,132],[80,102];
 # front sprocket cover with its cut-outs
 loft('engine',30,$no,sec(-68,38,90,138,5,12),sec(-30,42,86,142,5,12)); plate($cov,40,49,2.5,$no,[-25,134],[-46,137],[-60,128],[-64,112],[-58,94],[-42,85],[-27,88],[-31,102],[-32,118]);
 plate('dark',47,49.6,.4,$no,[-37,128],[-48,129],[-55,122],[-52,119],[-46,123],[-37,122]); plate('dark',47,49.6,.4,$no,[-37,94],[-44,92],[-53,99],[-51,103],[-43,98],[-37,99]); lathe($cov,14,30,$no,[48,110,-45],[1,0,0],[0,10],[2.5,9],[2.5,0]); $nut->(@$_,48,2.4) for [-31,130],[-57,125],[-55,95],[-32,90];
 # chain: a dark core with the plates of the links on it, over both sprockets
 my($z1,$y1,$r1,$z2,$y2,$r2)=(-48,110,11,$RZ,$RR,29); my($dz,$dy)=($z2-$z1,$y2-$y1); my $D=sqrt($dz**2+$dy**2); my $th=atan2($dy,$dz); my $al=POSIX::acos(($r1-$r2)/$D); my @p; my $arc=sub{my($cz,$cy,$r,$a,$b,$n)=@_; push @p,map{my $t=$a+($b-$a)*$_/$n;[$cz+$r*cos$t,$cy+$r*sin$t]}0..$n};
 $arc->($z1,$y1,$r1,$th+$al,$th+6.28319-$al,8); $arc->($z2,$y2,$r2,$th-$al,$th+$al,16); push @p,$p[0]; my $len=0; my @l=(0); for(1..$#p){$len+=sqrt(($p[$_][0]-$p[$_-1][0])**2+($p[$_][1]-$p[$_-1][1])**2);push @l,$len}
 my $on=sub{my $s=shift; $s-=$len while $s>$len; my $i=1; $i++ while $i<$#l&&$l[$i]<$s; my $k=($s-$l[$i-1])/(($l[$i]-$l[$i-1])||1); map{$p[$i-1][$_]+($p[$i][$_]-$p[$i-1][$_])*$k}0,1};
 my $n=int($len/13)*2; my @j=map{[$on->($len*$_/$n)]}0..$n; for my $i(0..$n-1){my($a,$b)=@j[$i,$i+1]; my @d=($b->[0]-$a->[0],$b->[1]-$a->[1]); my $L=sqrt($d[0]**2+$d[1]**2); $_/=$L for @d; my $x=$i%2?38.2:39.4; my $q=sub{my($u,$v)=@_;[$x,$a->[1]+$d[1]*$u+$d[0]*$v,$a->[0]+$d[0]*$u-$d[1]*$v]};
  my $h=3.1; my $w=1.5; my @o=($q->(-2.6,-1.6),$q->(-1.2,-$h),$q->(1.2,-$h),$q->($L*.5,-$w),$q->($L-1.2,-$h),$q->($L+1.2,-$h),$q->($L+2.6,-1.6),$q->($L+2.6,1.6),$q->($L+1.2,$h),$q->($L-1.2,$h),$q->($L*.5,$w),$q->(1.2,$h),$q->(-1.2,$h),$q->(-2.6,1.6)); @o=(@o[3..13],@o[0..2]); face($i%2?'chain2':'chain',[1,0,0],$no,@o); face('dark',[1,0,0],$no,map{my $z=$q->(@$_);[$x+.4,$z->[1],$z->[2]]}[-1.1,0],[0,-1.1],[1.1,0],[0,1.1]);
  for my $s(-1,1){my @e=map{my($u,$X)=@$_; my $z=$q->($u,$s*2);[$X,$z->[1],$z->[2]]}[0,34],[$L,34],[$L,37.6],[0,37.6]; my $o=$q->(0,$s*9); my $c=$q->(0,0); face('chain2',vsub($o,$c),$no,@e)}}
 # swingarm: one deep pressing that humps up under the shock, and the straight beam below it
 tube('arm',9,12,$no,[-44,122,-72],[51,122,-72]); plate('arm',41,50,2.5,$no,[-62,140],[-70,148],[-96,150],[-124,165],[-136,163],[-146,150],[-212,94],[-216,84],[-212,68],[-190,66],[-182,82],[-146,119],[-134,129],[-118,131],[-108,126],[-102,112],[-94,102],[-82,102],[-66,120]);
 plate('arm2',41,46,1.5,$no,[-90,118],[-108,114],[-150,101],[-196,86],[-196,67],[-150,81],[-108,95],[-90,100]); tube('arm',5,8,$no,[-30,152,-126],[46,152,-126]);
 plate('arm2',49,50.8,.6,$no,[-76,140],[-98,142],[-124,156],[-132,153],[-142,140],[-172,114],[-168,110],[-140,130],[-128,138],[-112,138],[-98,128],[-84,128]);
 $nut->($RZ,$RR,49,7,'alu'); lathe('steel',10,30,$no,[54,$RR,$RZ],[1,0,0],[0,4],[4,4],[4,0]); $nut->(-206,86,49,2.6); $nut->(-97,109,49,3.4); $nut->(-72,122,51,6); tube('steel',1.8,6,$no,[44,73,-210],[44,70,-228]);
 # hugger: springs from the hump and kicks up behind
 plate('arm',18,43,2,$no,[-122,161,43],[-134,167,42],[-158,169,36],[-184,171,30],[-184,163,30],[-164,158,34],[-150,150,40],[-140,150,43]);
 # shock, tilted forwards under the seat
 {my($a,$b)=([0,146,-124],[0,206,-90]); my $ax=norm(vsub($b,$a)); my $v=cross($ax,[1,0,0]); tube('alu',5.5,10,$no,$a,$b); my @h=map{my $t=$_/60; my $g=$_*.6283; vadd(lerp($a,$b,.12+$t*.74),vadd([cos($g)*14,0,0],vmul($v,sin($g)*14)))}0..60; tube($spr,3.1,6,$no,@h); lathe('alu',14,30,$no,$a,$ax,[4,8],[5,16],[8,16],[9,8]); lathe('alu',14,30,$no,$b,$ax,[-9,8],[-8,16],[-4,16],[0,9]); lathe('alu',12,30,$no,[-18,206,-90],[1,0,0],[0,8],[36,8]);}
 # foot controls
 if($C==3){ rside(1,sub{$rear->()}) } else {
  plate('arm',50,56,2,$no,[-50,134],[-62,136],[-69,122],[-66,92],[-52,78],[-42,80],[-42,90],[-54,98],[-56,114]); $nut->(-61,112,56,3); $nut->(-60,98,56,3); tube('arm',5.5,8,$no,[52,126,-58],[62,124,-45]); tube('grip2',[5,6.5,6.5,5],8,$no,[60,124,-45],[63,124,-45],[96,125,-45],[99,125,-45]); 
  tube('steel',3,6,$no,curve(2,[58,96,-46],[60,93,-24],[60,95,4],[60,99,18])); tube('grip2',[3.5,4.6,4.6,3.5],8,$no,[58,99,18],[61,99,18],[78,99,18],[80,99,18]); lathe('steel',10,30,$no,[52,96,-46],[1,0,0],[0,6],[9,6],[9,0]); tube('steel',1.8,5,$no,[60,96,-44],[60,116,-40]);}
 # side stand, down
 plate('arm',36,44,1.5,$no,[-40,88],[-62,88],[-60,70],[-46,68]); $nut->(-52,76,45,4.5); $part='stand_bike'; tube('gloss',[5,4.4,4,4],8,$no,[44,78,-52],[52,60,-44],[72,14,-22],[78,3,-15]); loft('gloss',30,$no,sec(-26,8,0,4,4,8,80),sec(-4,10,0,4,4,8,82)); tube('steel',2,5,$no,[43,74,-56],[60,36,-38]); tube('gloss',1.6,5,$no,[54,54,-41],[60,58,-16],[66,38,-10],[70,20,-25]); $part='body_bike';
}

if($D=~/F/){ for my $s(-1,1){ face('led',[0,.1,-1],$no,map{[$s*$_->[0],$Y->(552,555)+$_->[1],$Z->(552)-.8]}[39,-1.5],[54,-1.5],[54,1.5],[39,1.5]); loft('black',30,$no,sec($Z->(582),9,$Y->(582,562),$Y->(582,548),4,12,$s*46),sec($Z->(566),10,$Y->(566,563),$Y->(566,547),4,12,$s*46),sec($Z->(552),9.5,$Y->(552,561),$Y->(552,549),4,12,$s*46)); face('lens',[0,0,-1],$no,map{[$s*$_->[0],$Y->(548,544)-4+$_->[1],$Z->(530)-1]}[1,0],[9,0],[9,3],[1,3]);} }
$part='brake_bike'; loft('brake',30,$no,sec($Z->(562),20,$Y->(562,518),$Y->(562,482),3.5,12),sec($Z->(530),13,$Y->(530,508),$Y->(530,476),3.5,12));

#### everything that turns with the handlebars ####
$part='fork_bike'; my($cs,$sn)=(.9272,.3746); my $ax=[0,$cs,-$sn]; my $f=sub{my($x,$l,$o)=@_; [$x,$FR+$l*$cs+$o*$sn,$FZ-$l*$sn+$o*$cs-3]};
tube('steel',8.5,14,$mi,$f->(36,8,0),$f->(36,82,0)); tube('gold',[14,14,12.5,12.5],16,$mi,$f->(36,74,0),$f->(36,88,0),$f->(36,94,0),$f->(36,212,0)); lathe('black',14,30,$mi,$f->(36,146,0),$ax,[0,14],[11,14]); lathe('black',12,30,$mi,$f->(36,-12,0),$ax,[0,10],[6,13],[24,12],[32,9]); tube('steel',5,8,$no,[-47,$FR,$FZ],[47,$FR,$FZ]); lathe('black',12,30,$mi,$f->(36,208,0),$ax,[0,13.5],[10,13.5],[14,8],[14,0]);
for my $l(150,204){my @o=([-50,-11],[-50,10],[-18,18],[18,18],[50,10],[50,-11],[18,-20],[-18,-20]); my($a,$b)=map{my $L=$_;[map{$f->($_->[0],$L,$_->[1])}@o]}$l,$l+10; skin('black',1,$a,$b);cap('black',$a,1);cap('black',$b,0);done(30,'solid')}
# front fender: a pointed blade with a leg down the fork
{my @k=([1338,984,20,14],[1352,945,23,15],[1385,898,25,16],[1430,856,26,17],[1490,826,27,18],[1550,816,28,19],[1605,830,27,17],[1655,862,22,12],[1690,894,12,5]); skin('gray2',0,map{my($x,$y,$w,$d)=@$_; my($z,$h)=($Z->($x),$Y->($x,$y)); {my $l=sqrt(($h-$FR)**2+($z-$FZ)**2); if($l<91){$h=$FR+($h-$FR)*91/$l;$z=$FZ+($z-$FZ)*91/$l}} my $r=norm([0,$h-$FR,$z-$FZ]); my $p=sub{my($X,$D)=@_;[$X,$h-$r->[1]*$D,$z-$r->[2]*$D]}; [$p->(-$w,$d+6),$p->(-$w,$d*.45),$p->(-$w*.45,1.5),$p->(0,0),$p->($w*.45,1.5),$p->($w,$d*.45),$p->($w,$d+6)]}@k); done(38,[0,$FR,$FZ]);}
plate('gray2',24,33,2.5,$mi,$c->(1440,872,28),$c->(1500,842,30),$c->(1605,868,29),$c->(1608,905,30),$c->(1590,960,34),$c->(1582,1030,38),$c->(1562,1034,38),$c->(1548,975,35),$c->(1512,905,31),$c->(1460,895,29)); plate('dark',30,34.4,1,$mi,$c->(1520,862,31),$c->(1562,872,31),$c->(1535,880,31.5)); $bolt->(1572,975,36); $bolt->(1572,1010,38.5); $bolt->(1440,895,30);
if($D=~/B/){$cal->($Z->(1462),$Y->(1462,1024),-47,-.15)}else{plate('red',-48,-33,3,$no,$c->(1428,1000),$c->(1450,985),$c->(1490,1000),$c->(1488,1050),$c->(1455,1064),$c->(1430,1050))} tube('dark',2.6,6,$no,curve(4,$q->(1440,995,-44),$q->(1392,900,-40),$q->(1420,790,-24),$q->(1410,640,-20),[-24,300,132],[-50,326,122]));
# headlight mask. Half outlines from the front photo, each at its own depth: rim, brow, face
my $hl=sub{my($d,$dz,@p)=@_; [map{my($x,$y)=@$_; [$x*$d,240+($y-240)*$d,$dz+($y>257?($y-257)*-.75:($y-257)*.05)]}@p]}; my @m=([0,286],[17,285],[29,279],[34,257],[31,235],[25,221],[15,201],[0,200]);
skin('gray2',0,$hl->(.96,126,@m),$hl->(1.04,158,@m),$hl->(1,190,@m)); skin('mask',0,$hl->(1,190,@m),$hl->(.9,201,@m)); done(24,[0,240,140],mirror=>1);
{my @r=map{[$_->[0],$_->[1]]}@{$hl->(.9,201,@m)}; my @u=([0,257],[20,257],[25.5,249],[24.5,241],[17.5,234.5],[0,234.5]); my @l=([0,227],[19,228],[20,222.5],[10.5,208.5],[0,208]); my $V=sub{my($x,$y,$o)=@_;[$x,$y,201+($y>257?($y-257)*-.75:($y-257)*.05)+($o||0)]};
 # half of the face, with holes for both lamps
 my @f=(@r,reverse(@l),reverse(@u)); for my $t(ear(@f)){my @q=map{$V->(@$_)}@f[@$t]; my $n=cross(vsub($q[1],$q[0]),vsub($q[2],$q[0])); @q=@q[0,2,1] if $n->[2]<0; T(@q,'mask')} done(20,undef,mirror=>1);
 for my $o(\@u,\@l){my @p=@$o; my @out=map{my $x=$_->[0]; my $cy=($p[0][1]+$p[-1][1])/2; my $g=$D=~/A/?3.5:2; [$x?$x+$g+.2:0,$_->[1]+($_->[1]>$cy?$g:-$g)]}@p; my @a=map{$V->(@$_,1)}@out; my @b=map{$V->($_->[0],$_->[1],1.6)}@p; my @c=map{$V->($_->[0]*.95,$_->[1],-7)}@p; skin($D=~/A/?'frame':'gloss',0,\@a,\@b); skin('gloss',0,\@b,\@c); for my $t(@T){if($t->[3][2]<0){@$t[1,2]=@$t[2,1];$t->[3]=vmul($t->[3],-1)}} done(30,undef,mirror=>1)}
 $part='glow_bike'; for([$D=~/A/?'lampA':'lamp',\@u],[$D=~/A/?'lampB':'lamp2',\@l]){my($m,$o)=@$_; my @q=map{$V->($_->[0]*.96,$_->[1],-5)}@$o; my @g=(@q,map{mir($_)}reverse @q[1..$#q-1]); face($m,[0,0,1],$no,@g)} $part='fork_bike';}
# the painted cowl on each side, standing out from the mask
plate('gray2',31,45,3,$mi,[172,284,33],[197,257,38],[199,236,36],[196,214,31],[190,199,27],[176,206,33],[160,232,41],[152,262,43]);
plate('gray2',28,42,3,$mi,$c->(1400,522,34),$c->(1462,524,38),$c->(1490,560,43),$c->(1482,640,44),$c->(1448,700,40),$c->(1415,650,38),$c->(1405,590,37)); $bolt->(1424,556,40); $bolt->(1468,688,42); loft('black',35,$no,sec(118,26,206,270,3.6,12),sec(150,32,204,272,3.6,12));
# visor over the instrument
if($D!~/A/){my @v=([0,0],[12,1],[27,0],[33,-8]); my $row=sub{my($y,$z,$k,$dy)=@_; [[0,$y,$z],[13*$k,$y+$dy,$z-1],[28*$k,$y+$dy*.6,$z-5],[34*$k,$y-3,$z-17]]}; skin('gray2',0,$row->(314,140,1,1),$row->(311,150,1.02,1),$row->(292,164,.98,0)); skin('black',0,$row->(292,164,.98,0),$row->(276,178,.62,0),$row->(258,186,.3,0)); done(20,[0,285,110],mirror=>1); skin('black',0,[[0,314,140],[13,315,139],[28,314.6,135],[34,311,123]],[[0,284,118],[13,284,118],[28,284,117],[34,284,116]]); done(30,[0,290,170],mirror=>1); face('dash',[0,.4,-1],$no,[-21,289,120],[21,289,120],[21,310,134],[-21,310,134]);}
else{ my $v=sub{my($x,$y,$o)=@_; [$x,$y,138+(323-$y)*1.05-$x*$x*.012+($o||0)]}; my $tri=sub{my($m,@p)=@_; T(@p[@$_],$m) for ear(map{[$_->[0],$_->[1]]}@p); for my $t(@T){if($t->[3][2]<0){@$t[1,2]=@$t[2,1];$t->[3]=vmul($t->[3],-1)}} done(10,undef,mirror=>1)};
 $tri->('gray2',$v->(0,323),$v->(28,321),$v->(36,307),$v->(19,292),$v->(0,292)); $tri->('gray2',$v->(0,292),$v->(19,292),$v->(12,283,-3),$v->(0,283,-3)); $tri->('black',$v->(36,307),$v->(37,300,-4),$v->(22,280,-8),$v->(12,283,-3),$v->(19,292));
 my @o=($v->(0,323),$v->(28,321),$v->(36,307),$v->(37,300,-4),$v->(22,280,-8)); skin('black',0,\@o,[map{[$_->[0]*.94,$_->[1]+($_->[1]>310?1:0),$_->[1]>310?122:112]}@o]); done(30,[0,300,130],mirror=>1);
 my $w=sub{my($x,$y,$o)=@_;[$x,$y,201-($y-257)*.75+$o]}; $tri->('black',$w->(0,284,3),$w->(13,284,3),$w->(10,271,3.5),$w->(5,264,2.5),$w->(0,264,2.5)); skin('black',0,[$w->(13,284,3),$w->(10,271,3.5),$w->(5,264,2.5),$w->(0,264,2.5)],[$w->(14,284,-1),$w->(11,270,-1),$w->(5.5,263,-1),$w->(0,263,-1)]); done(30,[0,275,150],mirror=>1);
 face('dash',[0,.4,-1],$no,[-21,289,120],[21,289,120],[21,310,134],[-21,310,134]);
}

for my $s(1){tube('black',3.5,6,$mi,$q->(1470,600,40),$q->(1486,600,54)); loft('gloss',45,$mi,map{my($x,$w,$h)=@$_; [map{my $a=6.283185*$_/10; [$x,$Y->(1494,600)+sin($a)*$h,$Z->(1494)+cos($a)*$w]}0..9]}[50,7,5],[56,9,5.5],[80,8,4],[88,4,2]);}
if($D=~/F/){ for my $s(-1,1){ my $z=$Z->(1494); box('gloss',$s>0?56:-90,$s>0?90:-56,$Y->(1494,600)-3.4,$Y->(1494,600)+3.4,$z-2,$z+9,$no,2); face('led',[0,0,1],$no,map{[$s*$_->[0],$Y->(1494,600)+$_->[1],$z+9.5]}[60,-1.8],[87,-1.3],[87,1.3],[60,1.8]) } }
# bars with a round pad, gray grips, silver levers and one round mirror
tube('gloss',5.5,10,$no,curve(5,[-118,334,104],[-80,334,110],[-58,330,115],[-34,300,119],[-18,290,120],[0,289,120],[18,290,120],[34,300,119],[58,330,115],[80,334,110],[118,334,104])); tube('alu',3,6,$no,[-55,326,116],[55,326,116]); loft('pad',40,$no,map{my($x,$r)=@$_; [map{my $a=6.283185*$_/14; [$x,326+$r*cos$a,116+$r*sin$a]}0..13]}[-37,7],[-34,11],[34,11],[37,7]);
tube('grip',[14,14,8.6,8.6,8],12,$mi,[78,334,110],[81,334,110],[82,334,110],[116,334,104.5],[119,334,104]); box('black',62,78,322,344,102,122,$mi,4); tube('alu',2.8,6,$mi,curve(2,[64,328,120],[82,326,132],[104,325,130],[122,328,122])); box('black',-74,-52,336,350,104,124,$no,3); box('red',-70,-62,349,352,110,118,$no,1);
tube('black',3,6,$no,[70,338,112],[74,356,112],[80,368,110]); lathe('gloss',20,40,$no,[82,378,112],[0,.12,-1],[0,16],[2,19],[6,19],[8,17]); lathe('mirror',20,40,$no,[82,379,103.5],[0,.12,-1],[0,16.5],[.6,16],[.6,0]);
for my $s(-1,1){tube('dark',2.2,5,$no,curve(4,[$s*62,328,120],[$s*44,318,136],[$s*22,296,132],[$s*16,262,126]))}

sub gwheel{my($p,$R,$hw,$disc,$ds)=@_; $part=$p; my $r=$R-27; my $f=sub{my($x,$q,$an)=@_;[$x,$q*sin$an,$q*cos$an]};
 lathe('tyre',28,28,{open=>1},[0,0,0],[1,0,0],[-$hw+4,$r],[-$hw,$r+9],[-$hw+1,$R-10],[-$hw*.66,$R-2.5],[0,$R],[$hw*.66,$R-2.5],[$hw-1,$R-10],[$hw,$r+9],[$hw-4,$r]);
 my @g=map{my($x,$q)=@$_;[map{$f->($x,$q,6.283185*$_/28)}0..27]}([-$hw+3,$r+2],[-$hw+3,$r-3],[-$hw+7,$r-8],[$hw-7,$r-8],[$hw-3,$r-3],[$hw-3,$r+2]); skin('gloss',1,@g); inward($hw-6); done(30,undef);
 lathe('gloss',14,30,$no,[0,0,0],[1,0,0],[-$hw,0],[-$hw,9],[-14,12],[-10,16],[10,16],[14,12],[$hw,9],[$hw,0]);
 for my $k(0..4){my $a=6.283185*$k/5; my @i=([-7,-1],[7,-1],[7,1],[-7,1]); for my $s(-1,1){skin('gloss',1,[map{$f->($_->[0],12,$a+$s*.08+$_->[1]*.2)}@i],[map{$f->($_->[0]*.9,$r*.5,$a+$s*.09+$_->[1]*.1)}@i],[map{$f->($_->[0]*.9,$r-7,$a+$s*.3+$_->[1]*.075)}@i]); done(30,'solid')}}
 my $x=$ds*($hw+4); lathe($D=~/B/?'disc2':'disc',28,30,{open=>1},[$x,0,0],[$ds,0,0],[0,$disc],[3,$disc],[3,$disc-14],[0,$disc-14],[0,$disc]); for my $k(0..4){my $a=6.283185*$k/5; tube('black',3,5,$no,$f->($x+$ds,9,$a),$f->($x+$ds,$disc-10,$a+.3))}
 for my $k(0..23){my $a=6.283185*$k/24; my $s=$k%2?1:-1; face('dark',[0,sin$a,cos$a],$no,$f->($s*3,$R+.6,$a),$f->($s*$hw*.66,$R-1.9,$a+.16),$f->($s*$hw*.66,$R-1.9,$a+.21),$f->($s*3,$R+.6,$a+.06))}}
sub inward{my($hw)=@_; for my $t(@T){my $m=[map{($t->[0][$_]+$t->[1][$_]+$t->[2][$_])/3}0..2]; my $l=sqrt($m->[1]**2+$m->[2]**2)||1; my $to=[$m->[0]>$hw?1:$m->[0]<-$hw?-1:0,-$m->[1]/$l,-$m->[2]/$l]; if(dot($t->[3],$to)<0){@$t[1,2]=@$t[2,1];$t->[3]=vmul($t->[3],-1)}}}
gwheel('wheelF_bike',$FR,20,39,-1); gwheel('wheelR_bike',$RR,22,32,-1); lathe('steel',30,30,{open=>1},[34.5,0,0],[1,0,0],[0,28],[2.5,28],[2.5,20],[0,20],[0,28]); for my $k(0..4){my $a=6.283185*$k/5; tube('steel',3,5,$no,[35.5,9*sin$a,9*cos$a],[35.5,22*sin($a),22*cos($a)])} lathe('gloss',16,30,$no,[20,0,0],[1,0,0],[0,17],[12,14],[14,11],[14,0]);
}

{
# Mid-engined Italian supercar without a roof, at about 328 units per metre. Left is +X.
our(%P,$part,@T,$BEND); my($FA,$RA,$WR,$AR)=(455,-440,116,130); my $mi={mirror=>1}; my $no={};
# z, then x and y of: sill, lower side, waist line, shoulder, inner crease, and the height of the middle
my @K=([750,300,60,304,110,306,150,292,168,150,174,172],[700,322,50,330,118,334,170,316,194,160,188,184],[600,334,46,344,150,348,216,322,244,176,216,208],[530,336,46,346,190,352,256,326,280,186,234,226],[455,336,46,347,210,354,270,328,294,194,250,242],[370,334,46,344,200,350,262,324,291,204,268,262],[290,322,46,330,160,340,238,316,287,212,288,284],
 [200,316,46,322,130,334,222,308,292,222,312,310],[60,316,46,320,118,332,216,304,304,238,328,330],[-90,320,46,326,124,338,224,308,318,246,338,342],[-190,330,46,338,150,350,240,320,332,244,352,360],[-290,340,46,350,190,364,268,330,344,236,360,370],[-370,346,46,356,210,372,286,336,350,230,362,370],[-440,348,48,356,218,374,290,338,352,226,360,366],[-530,346,54,354,206,370,284,334,350,220,354,358],[-620,336,64,346,180,360,268,322,344,212,346,350],[-720,318,96,326,160,336,246,304,334,200,336,338]);
# seen from above, the nose and the tail curve back towards the sides
my $wrap=sub{my($x,$y,$z)=@{$_[0]}; my $q=($x/340)**2; $z-=$q*95*($z-520)/230 if $z>520; $z+=$q*46*(-$z-560)/160 if $z<-560; [$x,$y,$z]};
my %z=map{$_->[0]=>1}@K; for my $c($FA,$RA){$z{$c+$AR*$_}=1 for -1,-.985,-.92,-.8,-.63,-.42,-.2,0,.2,.42,.63,.8,.92,.985,1} for(my $z=735;$z>-715;$z-=36){my $near=0; abs($_-$z)<16 and $near=1 for keys %z; $z{$z}=1 unless $near} my @z=sort{$b<=>$a}keys %z;
my %memo; sub S1{my $z=shift; return $memo{$z} if $memo{$z}; my($xs,$yb,$xm,$ym,$xw,$yw,$xt,$yt,$xc,$yc,$y0)=@{at(\@K,$z)}; my($bx,$by)=($xs,$yb); for my $c($FA,$RA){my $d=abs($z-$c); if($d<=$AR+.01){my $h=$WR+sqrt(abs($AR**2-$d**2)); if($h>$by){$by=$h; my $k=($h-$WR)/$AR; $bx=$xs+($xw-$xs)*(.35+.6*$k)}}}
 my $m=$by+($yw-$by)*.45; $ym=$m if $m>$ym; $m=$bx+($xw-$bx)*.45; $xm=$m if $m>$xm; $memo{$z}=[[$bx,$by,$z],[$xm,$ym,$z],[$xw,$yw,$z],[$xt,$yt,$z],[$xc,$yc,$z],[0,$y0,$z]]}
$part='body_car'; my @S=map{S1($_)}@z; my($OF,$OR)=(200,-150); $BEND=$wrap;
my $flip=sub{my $ref=shift; for my $t(@T){my $g=[map{($t->[0][$_]+$t->[1][$_]+$t->[2][$_])/3}0..2]; if(dot($t->[3],vsub($g,$ref?$ref->($g):[0,150,$g->[2]]))<0){@$t[1,2]=@$t[2,1];$t->[3]=vmul($t->[3],-1)}}};
# one strip at a time: smooth along the car, sharp where two panels meet
my $strip=sub{my($j,$m,$ok)=@_; for my $i(0..$#S-1){my $zm=($z[$i]+$z[$i+1])/2; next unless $ok->($zm); Q($S[$i][$j],$S[$i+1][$j],$S[$i+1][$j+1],$S[$i][$j+1],$m)} $flip->(); done(40,undef,%$mi)};
$strip->($_,'paint',sub{1}) for 0..2; $strip->(3,'paint',sub{$_[0]>$OF||$_[0]<$OR}); $strip->(4,'paint',sub{$_[0]>$OF||$_[0]<-640}); $strip->(4,'carbon',sub{$_[0]<$OR&&$_[0]>-640});
# where the body is, to lay things on it: from the side (z,y) and from above (x,z)
my $side=sub{my($z,$y,$o)=@_; my $s=S1($z); for my $j(0..2){my($a,$b)=@$s[$j,$j+1]; next if $y>$b->[1]&&$j<2; my $k=($y-$a->[1])/(($b->[1]-$a->[1])||1); return [$a->[0]+($b->[0]-$a->[0])*$k+$o,$y,$z]}};
my $top=sub{my($x,$z,$o)=@_; my $s=S1($z); for my $j(reverse 2..4){my($a,$b)=@$s[$j,$j+1]; next if $x>$a->[0]&&$j>2; my $k=($x-$b->[0])/(($a->[0]-$b->[0])||1); return [$x,$b->[1]+($a->[1]-$b->[1])*$k+$o,$z]}};
my $lay=sub{my($m,$on,$o,$lv,@p)=@_; my $go; $go=sub{my($a,$b,$c,$n)=@_; if(!$n){T((map{$on->(@$_,$o)}$a,$b,$c),$m);return} my($d,$e,$f)=map{[($_->[0][0]+$_->[1][0])/2,($_->[0][1]+$_->[1][1])/2]}[$a,$b],[$b,$c],[$c,$a]; $go->(@$_,$n-1) for [$a,$d,$f],[$d,$b,$e],[$f,$e,$c],[$d,$e,$f]}; $go->(@p[@$_],$lv) for ear(@p); $flip->(); done(60,undef,%$mi)};
my $line=sub{my($m,$on,$w,$o,@p)=@_; for my $i(0..$#p-1){my($a,$b)=@p[$i,$i+1]; my($dx,$dy)=($b->[0]-$a->[0],$b->[1]-$a->[1]); my $l=sqrt($dx**2+$dy**2)||1; my($nx,$ny)=(-$dy/$l*$w,$dx/$l*$w); my $n=int($l/24)+1; for my $k(0..$n-1){my @c=map{my $t=$_/$n;[$a->[0]+$dx*$t,$a->[1]+$dy*$t]}$k,$k+1; Q($on->($c[0][0]+$nx,$c[0][1]+$ny,$o),$on->($c[1][0]+$nx,$c[1][1]+$ny,$o),$on->($c[1][0]-$nx,$c[1][1]-$ny,$o),$on->($c[0][0]-$nx,$c[0][1]-$ny,$o),$m)}} $flip->(); done(60,undef,%$mi)};
# a panel facing forwards or backwards: outline of [x,y], raised from z0 to z1
my $panel=sub{my($m,$z0,$z1,$bev,$o,@p)=@_; my $n=@p; my $ar=0; for(0..$n-1){my($a,$b)=@p[$_,($_+1)%$n];$ar+=$a->[0]*$b->[1]-$b->[0]*$a->[1]} @p=reverse @p if $ar<0; my @in; for my $i(0..$n-1){my($a,$b,$c)=@p[$i-1,$i,($i+1)%$n]; my @d1=($b->[0]-$a->[0],$b->[1]-$a->[1]); my @d2=($c->[0]-$b->[0],$c->[1]-$b->[1]); my $l1=sqrt($d1[0]**2+$d1[1]**2)||1; my $l2=sqrt($d2[0]**2+$d2[1]**2)||1; my @k=(-$d1[1]/$l1-$d2[1]/$l2,$d1[0]/$l1+$d2[0]/$l2); my $kk=$k[0]**2+$k[1]**2; $kk=.6 if $kk<.6; push @in,[$b->[0]+$k[0]*2/$kk*$bev,$b->[1]+$k[1]*2/$kk*$bev]}
 my $s=$z1>$z0?1:-1; my @A=map{[@{$_}[0,1],$z0]}@p; my @B=map{[@{$_}[0,1],$z1-$bev*$s]}@p; my @C=map{[@{$_}[0,1],$z1]}@in; for my $r([\@A,\@B],[\@B,\@C]){for my $i(0..$n-1){my $k=($i+1)%$n; my @q=($r->[0][$i],$r->[0][$k],$r->[1][$k],$r->[1][$i]); @q=reverse @q if $s<0; Q(@q,$m)}} for my $t(ear(@p)){my @q=@C[@$t]; @q=@q[0,2,1] if $s<0; T(@q,$m)} done(28,undef,%$o)};
# nose: mesh behind, then painted lip, the two slanted blades and the centre piece in front of it
{my @bk=([0,48],[318,48],[306,150],[0,172]); my @q=map{my $k=$_/6; [[318*$k,48,716],[306*$k,152,716]]}0..6; skin('mesh',0,@q); for my $t(@T){if($t->[3][2]<0){@$t[1,2]=@$t[2,1];$t->[3]=vmul($t->[3],-1)}} done(40,undef,%$mi);
 my $wide=sub{my($m,$z0,$z1,$b,@seg)=@_; for my $i(0..$#seg-1){my($a,$c)=@seg[$i,$i+1]; $panel->($m,$z0,$z1,$b,$mi,[$a->[0],$a->[1]],[$c->[0],$c->[1]],[$c->[0],$c->[2]],[$a->[0],$a->[2]])}};
 $wide->('paint',710,752,0,[0,150,172],[75,150,173],[150,148,174],[225,142,171],[292,132,168]); for my $j(0){my $s=$S[0]; Q([292,168,752],[306,150,752],[306,120,752],[292,132,752],'paint');for my $t(@T){if($t->[3][2]<0){@$t[1,2]=@$t[2,1];$t->[3]=vmul($t->[3],-1)}} done(30,undef,%$mi)}
 $panel->('paint',710,760,5,$mi,[92,150],[128,150],[196,64],[160,64]); $panel->('paint',710,757,5,$mi,[268,140],[304,140],[304,62],[284,62],[284,104]); $panel->('paint',710,756,4,$no,[-92,150],[92,150],[70,116],[-70,116]); $panel->('black',712,744,2,$no,[-66,96],[66,96],[60,90],[-60,90]); $panel->('black',712,744,2,$mi,[214,112],[280,120],[280,114],[218,104]);
 my @o=map{my $x=54*$_; [$x,752+20]}0..6; my @lo=map{[$_->[0],40,$_->[1]]}@o; my @up=map{[$_->[0],50,$_->[1]]}@o; my @bk2=map{[$_->[0],50,650]}@o; my @bk3=map{[$_->[0],40,650]}@o; skin('carbon',0,\@lo,\@up,\@bk2); done(30,[0,20,690],%$mi); skin('carbon',0,\@lo,\@bk3); done(30,[0,200,690],%$mi); $part='body_car'; plate('carbon',318,326,2,$mi,[772,40],[640,40],[650,84],[752,60]);}
# headlights: a dark slanted lens with the Y of light in it
$lay->('gloss',$top,1.6,2,[196,702],[290,672],[316,560],[298,560],[262,606],[214,650]); $part='glow_car'; $line->('glow',$top,3,3,[216,690],[262,656],[306,584]); $line->('glow',$top,3,3,[262,656],[286,666]); $line->('glow',$top,2.4,3,[224,664],[262,656]); $part='body_car';
$line->('dark',$top,1.8,1.2,[150,722],[176,600],[200,420],[222,206]); $lay->('mesh',$top,1.4,1,[60,330],[150,350],[176,262],[78,252]); 
# doors, waist crease shadow, side intakes, handle, filler cap
$line->('dark',$side,1.7,1.2,[186,296],[196,200],[172,56]); $line->('dark',$side,1.7,1.2,[172,56],[-96,56],[-118,130],[-132,220],[-128,318]); $line->('black',$side,2.4,1.6,[186,204],[20,196],[-120,204]);
$lay->('mesh',$side,2,2,[-140,214],[-140,120],[-172,66],[-286,66],[-300,120],[-262,196]); $lay->('mesh',$side,2,2,[-146,322],[-176,248],[-262,262],[-300,316]); $line->('paint',$side,5,7,[-150,190],[-292,92]); $lay->('black',$side,2,0,[20,236],[76,234],[72,226],[18,228]);
# sills, underbody and wheel wells
$BEND=undef; plate('carbon',300,352,4,$mi,[306,40],[316,66],[-296,66],[-304,40]); 
for my $r([720,$FA+$AR],[$FA-$AR,$RA+$AR],[$RA-$AR,-610]){my($a,$b)=map{S1($_)}@$r; my $w=310; face('dark',[0,-1,0],$no,[-$w,47,$r->[0]],[$w,47,$r->[0]],[$w,47,$r->[1]],[-$w,47,$r->[1]])}
for my $c($FA,$RA){my @r=([],[]); for my $k(0..12){my $a=-1.5708+3.14159*$k/12; my($y,$z)=($WR+cos($a)*$AR,$c+sin($a)*$AR); my $x=S1($z)->[0][0]; push @{$r[0]},$wrap->([$x-1,$y,$z]); push @{$r[1]},[205,$y,$z]} push @{$r[0]},$wrap->([S1($c+$AR)->[0][0]-1,48,$c+$AR]); push @{$r[1]},[205,48,$c+$AR]; unshift @{$r[0]},$wrap->([S1($c-$AR)->[0][0]-1,48,$c-$AR]); unshift @{$r[1]},[205,48,$c-$AR]; skin('dark',0,@r); my @w=@{$r[1]}; T([205,$WR,$c],$w[$_],$w[$_+1],'dark') for 0..$#w-1; done(30,undef,%$mi)}
$BEND=$wrap;
# tail: mesh, painted frame, Y lights, hexagonal exhaust, diffuser
{my @q=map{my $k=$_/6; [[318*$k,80,-690],[304*$k,330,-690]]}0..6; skin('mesh',0,@q); for my $t(@T){if($t->[3][2]>0){@$t[1,2]=@$t[2,1];$t->[3]=vmul($t->[3],-1)}} done(40,undef,%$mi);
 for my $s([0,100],[100,200],[200,304]){my($a,$b)=@$s; $panel->('paint',-688,-734,3,$mi,[$a,338-$a*.02],[$b,338-$b*.02],[$b,314-$b*.02],[$a,314-$a*.02])} $panel->('paint',-688,-726,3,$mi,[304,334],[338,246],[326,160],[318,110],[296,150],[304,246],[286,312]); $panel->('black',-688,-722,3,$no,[-150,268],[150,268],[118,240],[-118,240]); $panel->('black',-688,-720,3,$mi,[150,280],[290,300],[296,236],[236,226],[170,240]);
 $panel->('black',-688,-728,3,$no,[-112,190],[-60,238],[60,238],[112,190],[60,146],[-60,146]); lathe("steel",14,30,{open=>1},[$_,190,-726],[0,0,-1],[0,30],[22,30],[22,25],[0,25]) for -40,40; for my $x(-40,40){my @c=map{my $a=6.283185*$_/12;[$x+27*cos$a,190+27*sin$a,-730]}0..11; face('dark',[0,0,-1],$no,@c)}
 $BEND=undef; for my $k(0..3){plate('carbon',42+$k*68,48+$k*68,1,$mi,[-600,50],[-752,62],[-752,118],[-690,126])} face('carbon',[0,-1,-.3],$mi,[0,50,-600],[318,50,-600],[318,124,-712],[0,124,-712]); $BEND=$wrap; $panel->('plate',-722,-725,0,$no,[-52,266],[52,266],[52,243],[-52,243]);}
$part='brake_car'; for my $q([[214,268],[272,284]],[[272,284],[290,262]],[[214,268],[262,244]],[[214,268],[176,262]]){my($a,$b)=@$q; my($dx,$dy)=($b->[0]-$a->[0],$b->[1]-$a->[1]); my $l=sqrt($dx**2+$dy**2); my($nx,$ny)=(-$dy/$l*4.5,$dx/$l*4.5); $panel->('brake',-719,-724,0,$mi,[$a->[0]+$nx,$a->[1]+$ny],[$b->[0]+$nx*.6,$b->[1]+$ny*.6],[$b->[0]-$nx*.6,$b->[1]-$ny*.6],[$a->[0]-$nx,$a->[1]-$ny])}
$part='body_car'; $BEND=undef;
# engine cover: slats that narrow towards the tail, and a wing on two struts
for my $k(0..5){my $z=-218-$k*68; my $y=S1($z)->[5][1]; my $w=186-$k*9; loft('gloss',30,$no,map{my($dz,$h)=@$_; [[-$w,$y-2,$z+$dz],[-$w+30,$y+$h,$z+$dz],[$w-30,$y+$h,$z+$dz],[$w,$y-2,$z+$dz]]}[24,2],[10,17],[-22,13])}
plate('carbon',214,226,2,$mi,[-580,340],[-650,340],[-716,424],[-660,424]);
{my @r; for my $x(-352,-330,-230,0,230,330,352){my $y=426-abs($x)*.012; push @r,[[$x,$y,-634],[$x,$y+9,-654],[$x,$y+13,-700],[$x,$y+18,-764],[$x,$y+9,-764],[$x,$y-1,-700]]} skin('carbon',1,@r);cap('carbon',$r[0],1);cap('carbon',$r[-1],0);done(30,'solid')} plate('paint',350,357,2,$mi,[-622,400],[-772,394],[-780,462],[-684,456]);
# cockpit
{my($a,$b)=(S1($OF),S1($OR)); my @zz=(200,150,100,50,0,-50,-100,-150); my @o=map{S1($_)->[3]}@zz; my @n=map{[$_->[0]-34,$_->[1]+4,$_->[2]]}@o; my @w=map{[$_->[0]-44,112,$_->[2]]}@o; skin('black',0,\@o,\@n); done(50,[250,0,10],%$mi); skin('tan',0,\@n,[map{[$_->[0]-6,$_->[1]-70,$_->[2]]}@n]); done(30,[900,200,0],%$mi); skin('dark',0,[map{[$_->[0]-6,$_->[1]-70,$_->[2]]}@n],\@w); done(30,[900,200,0],%$mi);
 face('dark',[0,1,0],$no,[-262,112,-150],[262,112,-150],[262,112,200],[-262,112,200]); my @f=map{$a->[$_]}3..5; my @fd=([262,304,96],[190,318,90],[0,314,88]); skin('black',0,\@f,\@fd); done(40,[0,200,130],%$mi); skin('black',0,\@fd,[map{[$_->[0],112,124]}@fd]); done(30,[0,200,400],%$mi); my @r=map{$b->[$_]}3..5; skin('dark',0,\@r,[map{[$_->[0]*.86,112,-140]}@r]); done(30,[0,200,-500],%$mi);
 loft('black',30,$no,[[-44,112,-140],[44,112,-140],[44,196,-140],[-44,196,-140]],[[-44,112,40],[44,112,40],[44,216,40],[-44,216,40]],[[-52,112,100],[52,112,100],[52,290,96],[-52,290,96]]); face('dash',[0,.2,-1],$no,[-40,240,66],[40,240,66],[40,284,84],[-40,284,84]); face('dash',[0,.2,-1],$no,[108,282,86],[176,282,86],[176,308,88],[108,308,88]); loft('steel',30,$no,sec(-40,16,196,206,4,8),sec(30,16,210,224,4,8));}
for my $s(-1,1){my $x=142*$s; loft('tan',40,$no,sec(-108,78,118,164,4,16,$x),sec(-40,82,122,158,4,16,$x),sec(40,80,130,170,4,16,$x),sec(60,70,136,164,4,16,$x)); my @b; for my $r([150,82,24],[200,84,22],[262,80,20],[310,60,18],[330,46,17],[362,44,17],[376,34,13]){my($y,$w,$d)=@$r; my $z=-96-($y-150)*.2; push @b,[map{my $a=6.283185*($_+.5)/16; my($S,$C)=(sin$a,cos$a); [$x+$w*($C<=>0)*abs($C)**.55,$y,$z+$d*($S<=>0)*abs($S)**.6]}0..15]} loft('tan',40,$no,@b);}
lathe('dark',18,40,{open=>1},[142,276,58],[0,.32,-.95],[-5,40],[0,46],[5,40],[0,36],[-5,40]); lathe('steel',10,30,$no,[142,276,62],[0,.32,-.95],[0,13],[4,11],[4,0]); for my $a(.5,2.64,4.71){tube('dark',4,6,$no,[142,276,60],[142+cos($a)*40,276+sin($a)*38,60+sin($a)*13])} tube('dark',9,8,$no,[142,274,64],[142,256,108]);
# windscreen frame, roll hoops, mirrors
my @W=curve(4,[290,306,196],[264,362,112],[226,414,34]); tube('black',8,8,$mi,@W); tube('black',8,8,$no,map{[226-452*$_/8,414+8*sin(3.14159*$_/8),34]}0..8);
for my $s(-1,1){tube('gloss',12,8,$no,curve(3,[$s*76,330,-166],[$s*84,398,-160],[$s*112,420,-160],[$s*172,420,-160],[$s*200,398,-160],[$s*208,326,-166]))}
tube('carbon',6,6,$mi,[306,300,136],[346,344,128]); loft('paint',35,$mi,sec(150,24,334,360,4,8,374),sec(128,40,322,370,5,8,382),sec(104,38,324,368,5,8,380)); {my $r=sec(103,33,328,364,5,8,380); cap('mirror',$r,1); for my $t(@T){if($t->[3][2]>0){@$t[1,2]=@$t[2,1];$t->[3]=vmul($t->[3],-1)}} done(30,undef,%$mi)}
$part='glass_car'; {my @g; for my $i(0..$#W){push @g,[map{my $k=1-$_/3; [$W[$i][0]*$k,$W[$i][1]+(1-$k*$k)*(6+$i*.3),$W[$i][2]+(1-$k*$k)*14]}0..6]} skin('glass',0,@g); done(60,[0,250,-300]);}
# wheel: low tyre, deep rim with five double spokes, disc and caliper
$part='wheel_car'; {my($R,$hw,$r)=($WR,50,86); lathe('tyre',28,28,{open=>1},[0,0,0],[1,0,0],[-$hw+4,$r],[-$hw,$r+9],[-$hw+2,$R-9],[-$hw+14,$R-1],[$hw-14,$R-1],[$hw-2,$R-9],[$hw,$r+9],[$hw-4,$r]); lathe('disc',24,30,$no,[0,0,0],[1,0,0],[-9,62],[9,62]);
 for my $s(-1,1){my @p=([$hw-4,$r+2],[$hw-2,$r-3],[$hw-10,$r-7],[$hw-46,$r-12]); my @g=map{my($x,$q)=@$_;[map{my $a=6.283185*$_/28;[$s*$x,$q*sin$a,$q*cos$a]}0..27]}@p; skin(sub{$_[0]<2?'silver':'gloss'},1,@g); for my $t(@T){my $m=[map{($t->[0][$_]+$t->[1][$_]+$t->[2][$_])/3}0..2]; my $l=sqrt($m->[1]**2+$m->[2]**2); if(dot($t->[3],[$s*.6,-$m->[1]/$l,-$m->[2]/$l])<0){@$t[1,2]=@$t[2,1];$t->[3]=vmul($t->[3],-1)}} done(30,undef);
  lathe('gloss',14,30,$no,[$s*20,0,0],[$s,0,0],[0,18],[18,17],[23,12],[24,0]); my $f=sub{my($x,$q,$an)=@_;[$s*$x,$q*sin$an,$q*cos$an]};
  for my $k(0..4){for my $h(-1,1){my $a=6.283185*$k/5; my @i=([-5,-1],[5,-.8],[5,.8],[-5,1]); skin('silver',1,[map{$f->(34+$_->[0],14,$a+$h*.14+$_->[1]*.3)}@i],[map{$f->(37+$_->[0],46,$a+$h*.15+$_->[1]*.11)}@i],[map{$f->(42+$_->[0]*.8,$r-4,$a+$h*.24+$_->[1]*.075)}@i]); done(30,'solid')}}}}
}
# A version for further away: corners closer together than a grid of $g become one, and triangles without a surface go.
sub far{my($g,$name,@parts)=@_; for my $p(@parts){my %c; my $k=sub{join ',',map{POSIX::floor($_/$g+.5)}@{$_[0]}}; for my $t(@{$P{$p}}){for my $q(@$t[0..2]){my $c=$c{$k->($q)}||=[0,0,0,0]; $c->[$_]+=$q->[$_] for 0..2; $c->[3]++}}
 my %seen; for my $t(@{$P{$p}}){my @k=map{$k->($_)}@$t[0..2]; next if $k[0] eq $k[1]||$k[1] eq $k[2]||$k[0] eq $k[2]; my($i)=sort{$k[$a] cmp $k[$b]}0..2; next if $seen{join '|',@k[$i,($i+1)%3,($i+2)%3]}++; my @v=map{my $c=$c{$_}; [map{$c->[$_]/$c->[3]}0..2]}@k; push @{$P{"${p}_$name"}},[@v,@$t[3..$#$t]]}}}
{ my @p=qw(body_bike fork_bike wheelF_bike wheelR_bike body_car wheel_car); far(10,'far',@p[0..3]); far(30,'tiny',@p); }
emit($ARGV[0] or die "where to?");
