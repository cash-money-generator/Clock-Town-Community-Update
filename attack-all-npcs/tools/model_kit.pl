# Small modelling kit: every solid gets smooth normals, with hard edges where faces meet at more than its crease angle.
use strict; use warnings; use Compress::Zlib; use POSIX ();
our %X;
our %M=( # colour, how much of the sky it mirrors (0-255), and maybe a texture: name, units per tile (0: stretched over the whole part)
 paint=>[[236,112,0],150],paint2=>[[236,112,0],150],black=>[[26,26,30],0,'grain',90],gloss=>[[20,20,24],50],matte=>[[34,34,38],0,'grain',70],dark=>[[13,13,15],0],trim=>[[62,62,68],60],silver=>[[165,168,176],150],
 tyre=>[[36,36,38],0,'rubber',50],seat=>[[52,51,54],0,'seat',26],tan=>[[128,74,44],0,'leather',110],gray=>[[108,110,118],0,'grain',80],tank=>[[78,80,88],0,'grain',80],gray2=>[[68,70,77],0,'grain',80],mask=>[[52,53,59],0,'grain',80],gold=>[[176,128,40],150],
 engine=>[[36,36,40],0,'metal',60],fins=>[[58,58,64],0,'fins',26],clutch=>[[50,50,55],0,'clutch',0],alu=>[[176,180,186],0,'metal',50],steel=>[[92,94,100],140],bronze=>[[74,66,58],0,'metal',40],red=>[[200,22,20],70],
 grip=>[[150,152,154],0,'seat',14],plate=>[[255,255,255],0,'plate',0],pad=>[[255,255,255],0,'pad',0],dash=>[[255,255,255],0,'dash',0],disc=>[[170,172,176],0,'disc',0],mesh=>[[60,60,66],0,'mesh',34],carbon=>[[58,58,64],0,'carbon',30],
 lamp=>[[255,255,255],0,'lamp',0],lamp2=>[[255,255,255],0,'lamp2',0],glow=>[[255,250,225],0],brake=>[[255,30,16],0],glass=>[[40,60,80],0],mirror=>[[120,140,160],255],amber=>[[230,110,10],60]);
our %P; our $part; my $obj=0;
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
sub uvs{my($t,$bb)=@_; my $mt=$M{$t->[4]} or die "no material $t->[4]"; return [[0,0],[0,0],[0,0]] unless $mt->[2]; my $n=$t->[5]; my @a=map{abs}@$n; my $k=$a[0]>=$a[1]&&$a[0]>=$a[2]?0:$a[1]>=$a[2]?1:2; my($p,$q)=$k==0?(2,1):$k==1?(0,2):(0,1); if($mt->[3]){return [map{[$t->[$_][$p]/$mt->[3],-$t->[$_][$q]/$mt->[3]]}0..2]} my $c=$bb->{$t->[4]}; my $fl=($k==0&&$n->[0]>0)||($k==2&&$n->[2]<0); [map{my $u=($t->[$_][$p]-$c->[0][$p])/(($c->[1][$p]-$c->[0][$p])||1); [$fl?1-$u:$u,1-($t->[$_][$q]-$c->[0][$q])/(($c->[1][$q]-$c->[0][$q])||1)]}0..2]}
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
 for my $p(sort keys %P){next if $p eq 'tmp'; my @t=sort{$a->[4] cmp $b->[4]}@{$P{$p}}; my(@v,@g,%i,@cur,@tr); my($mat,$tex,$mode)=('','',''); my $plain=$p=~/^(brake|glass|light)/;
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
1;
