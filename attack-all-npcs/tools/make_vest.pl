# Makes both explosive vests: make_vest.pl <out.c>. They are made upright, with +X a side, +Y up and +Z the front, and
# turned into the space of Link's torso at the end, where +X is up and +Y is the front. 100 units are 1 unit in the game.
use strict; use FindBin; use lib $FindBin::Bin; require 'model_kit.pl'; our(%P,$part,%M,%X,@T); %P=(); $part='vest'; my $pi=3.14159265; srand(5);
sub mk{my($n,$w,$h,$f)=@_; $X{$n}=[$w,$h,[map{my $y=$_; map{my $v=$f->($_,$y); my $c=sub{int($_[0]<0?0:$_[0]>255?255:$_[0])}; ref $v?[map{$c->($_)}@$v]:$c->($v)}0..$w-1}0..$h-1]]}
my @R=([120,[455,0],[440,250],[300,430],[80,560],[-260,570],[-480,330],[-555,0]],[330,[470,0],[440,250],[290,420],[60,535],[-230,545],[-440,370],[-500,0]],[560,[440,0],[400,250],[250,410],[60,500],[-190,520],[-400,390],[-480,0]],[680,[360,0],[330,250],[200,400],[60,480],[-190,510],[-420,390],[-490,0]]);
sub half{my $h=shift; my $i=0; $i++ while $i<$#R-1&&$h>$R[$i+1][0]; my($a,$b)=@R[$i,$i+1]; my $k=($h-$a->[0])/($b->[0]-$a->[0]); $k=1.3 if $k>1.3; $k=-.6 if $k<-.6; map{my $j=$_; [map{$a->[$j][$_]+($b->[$j][$_]-$a->[$j][$_])*$k}0,1]}1..7}
# a point of the body: $t goes from 0 (front) over 6 (back) to 12, and the direction outwards
sub body{my($t,$h,$off)=@_; my @q=half($h); my @c=((map{[$_->[1],$_->[0]]}@q),(map{[-$_->[1],$_->[0]]}reverse @q[1..5])); $t-=12*POSIX::floor($t/12); my $i=int $t; my $k=$t-$i; my @p=map{$c[($i+$_)%12]}-1..2;
 my @o=map{my $d=$_; my($a,$b,$c2,$e)=map{$_->[$d]}@p; .5*(2*$b+($c2-$a)*$k+(2*$a-5*$b+4*$c2-$e)*$k**2+(3*$b-$a-3*$c2+$e)*$k**3)}0,1; my @g=map{my $d=$_; my($a,$b,$c2,$e)=map{$_->[$d]}@p; .5*(($c2-$a)+2*(2*$a-5*$b+4*$c2-$e)*$k+3*(3*$b-$a-3*$c2+$e)*$k**2)}0,1; my $l=sqrt($g[0]**2+$g[1]**2)||1; my @n=(-$g[1]/$l,$g[0]/$l); @n=(-$n[0],-$n[1]) if $n[0]*$o[0]+$n[1]*($o[1]+30)<0; ([$o[0]+$n[0]*$off,$h,$o[1]+$n[1]*$off],[$n[0],0,$n[1]])}
sub tof{my $x=shift; my $s=$x<0?-1:1; $x=abs $x; my($a,$b)=(0,3.2); for(1..18){my $m=($a+$b)/2; (body($m,360,0))[0][0]<$x?($a=$m):($b=$m)} $s*$a}
# a sleeve around the body from height to height; offsets may be functions of t
sub band{my($m,$n,$cr,@h)=@_; my @r=map{my($h,$o)=@$_; [map{my $t=12*$_/$n; my $q=ref $o?$o->($t):$o; my $hh=ref $h?$h->($t):$h; (body($t,$hh,$q))[0]}0..$n-1]}@h; skin($m,1,@r); done($cr,'solid')}
# a flat strap along a path of [x,y,z] with a sideways direction per point, a width and a thickness
sub strap{my($m,$w,$th,$o,@p)=@_; my $c=[0,300,-20]; my @r; for my $i(0..$#p){my $d=norm(vsub($p[$i<$#p?$i+1:$i],$p[$i?$i-1:0])); my $g=vsub($p[$i],$c); my $out=norm(vsub($g,vmul($d,dot($g,$d)))); my $s=cross($d,$out); push @r,[vadd($p[$i],vmul($s,-$w)),vadd($p[$i],vmul($s,$w)),vadd($p[$i],vadd(vmul($s,$w),vmul($out,$th))),vadd($p[$i],vadd(vmul($s,-$w),vmul($out,$th)))]} skin($m,1,@r); cap($m,$r[0],1); cap($m,$r[-1],0); done(30,'solid',%{$o||{}})}
sub shoulders{my($m,$w,$th,$x)=@_; strap($m,$w,$th,{mirror=>1},map{[$x,@$_]}[560,415],[690,350],[815,262],[905,130],[985,-70],[1000,-280],[850,-470],[640,-480],[540,-470])}
%M=(canvas=>[[150,124,80],0,'weave',150],trim=>[[104,72,42],0,'leather',150],leather=>[[126,80,44],0,'leather',160],dark=>[[34,33,36],0],metal=>[[150,150,156],110],brass=>[[196,150,52],120],red=>[[232,232,232],0,'tnt',0],paper=>[[222,190,132],0],fuse=>[[226,214,170],0,'rope',40],rope=>[[206,170,106],0,'rope',60],glow=>[[255,60,34],0],
 bomb=>[[44,50,84],120],cap=>[[120,122,134],110],wood=>[[176,116,64],0,'planks',300],iron=>[[84,84,92],60],skull=>[[255,255,255],0,'skullt',0],face=>[[255,255,255],0,'clock',0],olive=>[[104,108,72],0,'weave',110],olived=>[[74,78,52],0,'weave',110],c4=>[[214,206,178],0,'c4t',0],tape=>[[30,30,32],0],wr=>[[205,34,28],0],wb=>[[40,86,190],0],wy=>[[232,196,40],0],glowt=>[[255,255,255],0,'timer',0],black=>[[26,27,30],25]);
mk('weave',32,32,sub{my($x,$y)=@_; my $k=(($x>>1)+($y>>1))&1; my $s=($y==1||$y==2)?-45*(($x>>2)&1):0; 205+($k?26:-10)+$s+rand(26)-13});
mk('leather',32,32,sub{my($x,$y)=@_; my $s=($x==3||$x==28)&&($y%6<4); 190+30*sin($x*.7+sin($y*.5))+rand(34)-17+($s?50:0)});
mk('rope',16,16,sub{my($x,$y)=@_; my $k=($x+$y)%8; 150+100*sin($k/8*$pi)+rand(16)});
mk('planks',32,32,sub{my($x,$y)=@_; my $e=$x%8; ($e==0?90:200+18*sin($x*3.7)+22*sin($y*.4+$x))+rand(20)-10});
my @G=(T=>[qw(11111 00100 00100 00100 00100)],N=>[qw(10001 11001 10101 10011 10001)],C=>[qw(01111 10000 10000 10000 01111)],4=>[qw(10010 10010 11111 00010 00010)]); my %G=@G;
my $txt=sub{my($s,$x0,$y0,$k,$x,$y)=@_; my $i=0; for my $c(split //,$s){my($a,$b)=(int(($x-$x0-$i*6*$k)/$k),int(($y-$y0)/$k)); return 1 if $x>=$x0+$i*6*$k&&$y>=$y0&&$a<5&&$b<5&&substr($G{$c}[$b],$a,1); $i++} 0};
mk('tnt',32,64,sub{my($x,$y)=@_; my $n=rand(14)-7; my $l=$y>=22&&$y<=40; my @c=$l?(236,214,150):(204,34,26); @c=(120,20,16) if !$l&&($y%16<1); @c=(40,24,18) if $l&&($y==22||$y==40); @c=(150,24,18) if $l&&$txt->('TNT',7,28,1,$x,$y)||($l&&$txt->('TNT',7,29,1,$x,$y)); map{$_+$n}@c;[map{$_+$n}@c]});
mk('clock',32,32,sub{my($x,$y)=@_; my($a,$b)=($x-15.5,$y-15.5); my $r=sqrt($a*$a+$b*$b); my $an=atan2($a,-$b); my @c=(246,240,220); for my $k(0..11){my $q=$k*$pi/6; @c=(40,36,40) if sqrt(($a-12.5*sin$q)**2+($b+12.5*cos$q)**2)<($k%3?.8:1.5)} for my $h([0,11,.9],[-.62,8,1.3]){my($q,$L,$w)=@$h; my($s,$c)=(sin$q,-cos$q); my $u=$a*$s+$b*$c; my $v=abs($a*$c-$b*$s); @c=(30,26,30) if $u>-2&&$u<$L&&$v<$w} @c=(200,30,24) if $r<1.8; [@c]});
mk('skullt',32,32,sub{my($x,$y)=@_; my($a,$b)=(abs($x-15.5),$y-14); my $h=($a/10)**2+(($b+1)/9)**2<1||($a<6&&$b>4&&$b<13); $h=0 if (($a-4.6)/3)**2+(($b)/3.2)**2<1||($a<1.4&&$b>4&&$b<7)||($b>8&&$b<13&&(int$a)%3==2); $h?[238,232,214]:[118,74,40]});
mk('timer',32,16,sub{my($x,$y)=@_; my %s=(0=>'abcdef',1=>'bc',3=>'abgcd',5=>'afgcd',8=>'abcdefg'); my $on=0; my $p=2; for my $c(0,0,':',1,3){if($c eq ':'){$on=1 if $x==$p&&($y==5||$y==10);$p+=2;next} my $q=$x-$p; my $s=$s{$c}; if($q>=0&&$q<6){$on=1 if ($y==2&&$q>0&&$q<5&&$s=~/a/)||($y==7&&$q>0&&$q<5&&$s=~/g/)||($y==13&&$q>0&&$q<5&&$s=~/d/)||($q==5&&$y>2&&$y<7&&$s=~/b/)||($q==5&&$y>7&&$y<13&&$s=~/c/)||($q==0&&$y>2&&$y<7&&$s=~/f/)||($q==0&&$y>7&&$y<13&&$s=~/e/)} $p+=7} $on?[255,60,34]:[38,8,8]});
mk('c4t',32,32,sub{my($x,$y)=@_; my $l=$y>8&&$y<22&&$x>3&&$x<28; my $n=rand(12)-6; my $t=$txt->('C4',10,13,1,$x,$y)&&$l; [map{$_+$n}($t?(40,40,36):$l?(232,196,60):(214,206,178))]}); $X{env}=[16,16,[map{my $k=$_/15;(215-120*$k)x16}0..15]];
sub stick{my($x,$y0,$y1,$r,$m,$off)=@_; my($p,$n)=body(tof($x),($y0+$y1)/2,$off); my $z=$p->[2]; my $X=$p->[0]; lathe($m,8,50,{open=>1},[$X,$y0,$z],[0,1,0],[0,$r],[$y1-$y0,$r]); lathe('paper',8,50,{},[$X,$y0,$z],[0,1,0],[$y1-$y0-4,$r],[$y1-$y0+5,$r*.8],[$y1-$y0+6,$r*.35]); lathe('paper',8,50,{},[$X,$y0,$z],[0,1,0],[-6,$r*.35],[-5,$r*.8],[4,$r]); [$X,$y1,$z]}


# ---- Dynamite and an alarm clock
$part = 'vest_dynamite'; my $no = {}; my $mi = { mirror => 1 };

band('canvas',14,40,[110,14],[330,16],[560,16],[680,14]); band('trim',14,40,[96,10],[100,34],[150,34],[156,10]); band('trim',14,40,[645,10],[650,30],[690,28],[694,8]); shoulders('trim',88,34,245);
my @top=map{stick($_,180,640,84,'red',92)}-405,-250,-85,85,250,405;
my $o=sub{my $h=shift; sub{my $t=shift; $t-=12 if $t>6; my $k=(2.75-abs $t)/.55; $k=0 if $k<0;$k=1 if $k>1; $k=$k*$k*(3-2*$k); 18+$h+$k*148}}; for my $y(235,530){band('leather',24,40,[$y-34,$o->(-14)],[$y-32,$o->(12)],[$y+32,$o->(12)],[$y+34,$o->(-14)])}
# Buckles
for my $x(-330,330){for my $y(235,530){my($p,$n)=body(tof($x),$y,190); tube('brass',9,5,$no,map{vadd($p,vadd(vmul([$n->[2],0,-$n->[0]],$_->[0]),[0,$_->[1],0]))}[-46,-48],[46,-48],[46,48],[-46,48],[-46,-48])}}
# The alarm clock
my $z=690; lathe(sub{$_[0]<3?'brass':'brass'},14,40,{open=>1},[0,390,$z-110],[0,0,1],[0,120],[6,168],[84,172],[104,160],[104,142],[92,136]); lathe('face',14,40,$no,[0,390,$z-110],[0,0,1],[90,138],[92,137]);
for my $s(1){lathe('brass',9,50,$mi,[104,560,$z-60],norm([.42,1,0]),[-22,78],[0,76],[26,58],[42,26],[46,6]); tube('metal',9,5,$mi,[70,505,$z-60],[96,540,$z-60]); tube('metal',11,6,$mi,[90,250,$z-60],[120,200,$z-50])} lathe('glow',7,50,$no,[0,560,$z-60],[0,1,0],[0,30],[26,34],[52,26],[64,8]); tube('metal',8,5,$no,[0,535,$z-60],[0,575,$z-60]);
# Fuses, twisted together behind the clock
for my $p(@top){tube('fuse',10,3,$no,curve(2,$p,vadd($p,[-$p->[0]*.12,75,20]),[$p->[0]*.45,735,$p->[2]+60],[$p->[0]*.12,650,$z-95]))}

# ---- Plastic explosives in pouches, and a timer
our $BEND; $part = 'vest_plastic';

band('olive',18,40,[90,18],[330,26],[560,26],[690,22]); band('olived',18,40,[86,20],[90,46],[150,46],[156,20]); shoulders('olive',100,46,250); strap('olived',72,16,$mi,map{[250,@$_]}[930,170],[1012,30],[1034,-70],[1046,-200]);
# Pouches with a brick in each
for my $x(-345,-115,115,345){my($p,$n)=body(tof($x),300,24); my $a=atan2($n->[0],$n->[2]); my $rot=sub{my $v=shift; [$p->[0]+$v->[0]*cos($a)+$v->[2]*sin($a),$v->[1],$p->[2]-$v->[0]*sin($a)+$v->[2]*cos($a)]}; $BEND=$rot; box('c4',-88,88,210,520,12,112,$no,10); box('olived',-104,104,176,350,-6,128,$no,14); box('olive',-60,60,250,300,126,140,$no,5); box('tape',-92,92,430,462,8,117,$no,2); $BEND=undef; }
# The timer on his chest, with wires to every brick
$BEND=undef; box('black',-165,165,560,690,430,560,$no,16); box('metal',-150,150,574,676,556,566,$no,4); face('glowt',[0,0,1],$no,[-134,590,569],[134,590,569],[134,662,569],[-134,662,569]); box('glow',-150,-122,694,716,480,510,$no,4); box('wr',110,146,690,708,476,512,$no,6);
my $i=0; for my $x(-345,-115,115,345){my($p,$n)=body(tof($x),520,90); for my $k(0,1){my $c=('wr','wb','wy','wr','wy','wb','wb','wr')[$i++]; my $q=vadd($p,[($k-.5)*60,0,0]); tube($c,10,3,$no,curve(2,$q,vadd($q,[($k-.5)*50,70,20]),[$x*.6+($k-.5)*50,600+$k*20,$p->[2]+90],[($x<0?-1:1)*160,610+30*$k,500]))}}
tube('black',[10,7,4],5,$no,[140,690,450],[165,860,430],[190,1010,410]); for my $s(1){my($p,$n)=body(3.4,300,40); box('black',$p->[0]-20,$p->[0]+26,250,340,$p->[2]-70,$p->[2]+70,$mi,8)}

# ---- What lights up is a part of its own, and the display never gets dark.
for my $v ('dynamite', 'plastic') { my @t = @{$P{"vest_$v"}};
    for my $t (@t) { $_ = [@$_[1,2,0]] for @$t[0..2]; $t->[3] = [map { [@$_[1,2,0]] } @{$t->[3]}] }
    $P{"light_vest_$v"} = [grep { $_->[4] eq 'glow' } @t]; $P{"glow_vest_$v"} = [grep { $_->[4] eq 'glowt' } @t]; delete $P{"glow_vest_$v"} unless @{$P{"glow_vest_$v"}};
    $P{"vest_$v"} = [grep { $_->[4] !~ /^glow/ } @t] }
my ($out, $raw) = @ARGV; emit($out);
if ($raw) { for my $v ("dynamite", "plastic") { my @t = map { my $t = $_; [(map { [@{$t->[$_]}[2,0,1]] } 0..2), [map { [@$_[2,0,1]] } @{$t->[3]}], @$t[4,5]] } map { @{$P{$_} || []} } "vest_$v", "light_vest_$v", "glow_vest_$v"; sheet(512, 512, 1, 1); put(\@t, 4000, 480, 0, 0, -.3, .12, 1000); open my $o, ">:raw", "$raw.$v"; print $o raw(); close $o; save("$raw.$v.png") } } local $/; open my $f, '<', $out or die; my $c = <$f>; close $f;
$c =~ s{// Generated by.*}{// Generated by tools/make_vest.pl. In the space of Link's torso, where 100 units are 1 unit in the game.}; open $f, '>', $out; print $f $c; close $f; unlink $out =~ s/\.c$/.h/r;
