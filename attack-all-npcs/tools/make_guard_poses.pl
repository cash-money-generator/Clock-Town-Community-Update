# Finds joint angles for fighting poses, starting from the guard's own crouched stance. Units: 1 = 1 game unit, +Z ahead, -X is his right.
use strict; my(%par,%pos,@ord); open my $f,'<',"sdn.skel"; while(<$f>){my($l,$p,@q)=split; $par{$l}=$p;$pos{$l}=[map{$_*.01}@q]; push @ord,$l}
open $f,'<','an_tome03.txt'; my @b=split' ',(<$f>)[14]; my $K=3.14159265/32768;
sub mm{my($a,$b)=@_; [map{my $r=$_; [map{my $c=$_; $a->[$r][0]*$b->[0][$c]+$a->[$r][1]*$b->[1][$c]+$a->[$r][2]*$b->[2][$c]}0..2]}0..2]} sub mv{my($m,$v)=@_; map{$m->[$_][0]*$v->[0]+$m->[$_][1]*$v->[1]+$m->[$_][2]*$v->[2]}0..2}
sub eul{my($x,$y,$z)=map{$_*$K}@_; my($sx,$cx,$sy,$cy,$sz,$cz)=(sin$x,cos$x,sin$y,cos$y,sin$z,cos$z); [[$cy*$cz,$sx*$sy*$cz-$cx*$sz,$cx*$sy*$cz+$sx*$sz],[$cy*$sz,$sx*$sy*$sz+$cx*$cz,$cx*$sy*$sz-$sx*$cz],[-$sy,$sx*$cy,$cx*$cy]]}
sub fk{my($j,@only)=@_; my(%R,%T); for my $l(@only){my $r=eul(@$j[3*$l..3*$l+2]); if($l==1){$R{1}=$r;$T{1}=[map{$_*.01}@$j[0..2]]}else{my $p=$par{$l}; my @o=mv($R{$p},$pos{$l}); $T{$l}=[map{$T{$p}[$_]+$o[$_]}0..2]; $R{$l}=mm($R{$p},$r)}} (\%R,\%T)}
sub d2{my($a,$b)=@_; my $s=0; $s+=($a->[$_]-$b->[$_])**2 for 0..2; $s} sub nrm{my $l=sqrt($_[0]**2+$_[1]**2+$_[2]**2); map{$_/$l}@_}
sub climb{my($j,$vars,$cost)=@_; my $best=$cost->($j); my $step=3000; while($step>25){my $imp=0; for my $v(@$vars){for my $s($step,-$step){my $o=$j->[$v]; $j->[$v]+=$s; my $c=$cost->($j); if($c<$best-1e-6){$best=$c;$imp=1;last}else{$j->[$v]=$o}}} for(1..12){my @o=@$j; $j->[$_]+=(rand(2)-1)*$step for @$vars; my $c=$cost->($j); if($c<$best-1e-6){$best=$c;$imp=1}else{@$j=@o}} $step*=.6 unless $imp} $best}
srand(5); my @up=(1,9,10,11,12,13,14,15,16); my @legs=(1,2,3,4,5,6,7,8);
my %want=( # right hand, spear direction, left grip distance or a point for the left hand, torso [lean ahead, turn left] in degrees added
 ready=>[[-10,27,3],[.22,.10,1],13,[0,-14]], draw=>[[-13,31,-9],[.2,-.02,1],15,[-10,-36]], thrust=>[[-5,31,20],[.06,-.03,1],-7,[20,24]],
 windup=>[[-17,34,2],[-.85,.22,-.35],[-4,31,10],[-6,-44]], sweep=>[[-7,30,19],[-.25,-.05,1],[-1,28,17],[10,-4]], follow=>[[7,29,17],[1,-.02,.35],[10,30,10],[8,38]],
 hurt=>[[-15,30,4],[-.5,.75,.4],[9,30,6],[-26,10]], slump=>[[-12,48,12],[.1,1,.12],6,[22,-6]], leap=>[[-12,42,2],[.15,-.25,1],14,[-4,-20]] );
my %out; my @base=@b; my $w=.9;
for my $n(qw(ready draw thrust windup sweep follow hurt leap slump)){my($h,$dir,$grip,$tw)=@{$want{$n}}; my @dir=nrm(@$dir); my @j=@{$out{ready}||\@b}; my @s=@j;
 my($R0,$T0)=fk(\@b,@up); my @hd0=mv($R0->{9},[1,0,0]); my @f0=mv($R0->{9},[0,1,0]); my($le,$tu)=map{$_*.0174533}@$tw;
 my $rot=sub{my($x,$y,$z)=@_; ($y,$z)=($y*cos$le-$z*sin$le,$y*sin$le+$z*cos$le); ($x*cos$tu+$z*sin$tu,$y,-$x*sin$tu+$z*cos$tu)}; my @hd=$rot->(@hd0); my @sd0=mv($R0->{9},[0,0,1]); my @sd=$rot->(@sd0);
 my $c1=sub{my($R,$T)=fk($_[0],1,9); 200*(d2([mv($R->{9},[1,0,0])],\@hd)+d2([mv($R->{9},[0,0,1])],\@sd))}; climb(\@j,[27..29],$c1);
 my $head=sub{my $c=0;my($R,$T)=fk($_[0],1,9,16); my @a=mv($R->{16},[1,0,0]); my($Rb,$Tb)=fk(\@b,1,9,16); 100*(d2(\@a,[mv($Rb->{16},[1,0,0])])+d2([mv($R->{16},[0,0,1])],[mv($Rb->{16},[0,0,1])]))}; climb(\@j,[48..50],$head);
 my @k=@j; my $reg=sub{my($j,@v)=@_; my $c=0; $c+=(($j->[$_]-$k[$_])*$K)**2 for @v; $c};
 my $c2=sub{my($R,$T)=fk($_[0],1,9,13,14,15); my @s=mv($R->{15},[0,-1,0]); my @g=mv($R->{15},[3.4,0,.3]); d2([map{$T->{15}[$_]+$g[$_]}0..2],$h)+500*d2(\@s,\@dir)+$w*$reg->($_[0],39..47)}; my $e=climb(\@j,[39..47],$c2);
 my($R,$T)=fk(\@j,1,9,13,14,15); my @s2=mv($R->{15},[0,-1,0]); my @g=mv($R->{15},[3.4,0,.3]); my @at=map{$T->{15}[$_]+$g[$_]}0..2; my $lt=ref $grip?$grip:[map{$at[$_]+$s2[$_]*$grip}0..2];
 my $c3=sub{my($R,$T)=fk($_[0],1,9,10,11,12); my @p=mv($R->{12},[3.4,0,0]); my @ax=mv($R->{12},[0,1,0]); my $dt=abs($ax[0]*$s2[0]+$ax[1]*$s2[1]+$ax[2]*$s2[2]); d2([map{$T->{12}[$_]+$p[$_]}0..2],$lt)+(ref$grip?0:12*(1-$dt))+$w*$reg->($_[0],30..38)}; my $e3=climb(\@j,[30..38],$c3);
 printf "%-7s right %.2f left %.2f\n",$n,$e,$e3; $out{$n}=[@j]}
# legs: feet relative to where they stand in the stance; forward cycle then side cycle. Each: [left x,y,z],[right x,y,z], hips up
my %step=(f0=>[[0,0,9],[0,0,-9],0],f1=>[[0,0,0],[0,6,0],1],f2=>[[0,0,-9],[0,0,9],0],f3=>[[0,6,0],[0,0,0],1],s0=>[[4,0,0],[-4,0,0],-.5],s1=>[[-2,0,0],[0,4,0],.5],s2=>[[-5,0,0],[5,0,0],1],s3=>[[1,4,0],[1,0,0],.5],lunge=>[[2,0,17],[-2,0,-12],-4],jump=>[[0,3,7],[0,6,-7],2],crouch=>[[0,0,0],[0,0,0],-4.5],kneel=>[[7,3,9],[-6,2.5,-13],-12.5,1]);
{my($R,$T)=fk(\@b,@legs); my %foot=map{$_=>$T->{$_}}5,8; my %fr=map{my $l=$_; $l=>[mv($R->{$l},[1,0,0])]}5,8; my %fs=map{my $l=$_; $l=>[mv($R->{$l},[0,0,1])]}5,8;
for my $n(sort keys %step){my($l,$r,$up,$abs)=@{$step{$n}}; my @j=@b; $j[1]+=$up*100; my @k=@j; my $e=0; for my $q([5,$l,[9..17]],[8,$r,[18..26]]){my($ft,$o,$v)=@$q; my @t=map{($abs?0:$foot{$ft}[$_])+$o->[$_]}0..2; my @ch=(1,2,$ft-2,$ft-1,$ft); my $c=sub{my($R,$T)=fk($_[0],@ch); my $g=0; $g+=(($_[0][$_]-$k[$_])*$K)**2 for @$v; 3*d2($T->{$ft},\@t)+($abs&&$ft==8?0:20)*(d2([mv($R->{$ft},[1,0,0])],$fr{$ft})+d2([mv($R->{$ft},[0,0,1])],$fs{$ft}))+.4*$g}; $e+=climb(\@j,$v,$c)} printf "%-6s legs %.2f\n",$n,$e; $out{$n}=[@j]}}
open my $o,'>','poses.txt'; for my $n(qw(ready draw thrust windup sweep follow hurt leap slump f0 f1 f2 f3 s0 s1 s2 s3 lunge jump crouch kneel)){my @j=map{my $x=int($_); $x-=65536 while $x>32767; $x+=65536 while $x<-32768; $x}@{$out{$n}}; print $o "@j\n"}
