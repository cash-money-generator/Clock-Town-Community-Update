# Finds the pose of a guard who sits in the door of a helicopter behind a machine gun, and prints its joints. Same units as make_guard_poses.pl.
use strict; my(%par,%pos,@ord); open my $f,'<',"sdn.skel"; while(<$f>){my($l,$p,@q)=split; $par{$l}=$p;$pos{$l}=[map{$_*.01}@q]; push @ord,$l}
open $f,'<','an_tome03.txt'; my @b=split' ',(<$f>)[14]; my $K=3.14159265/32768;
sub mm{my($a,$b)=@_; [map{my $r=$_; [map{my $c=$_; $a->[$r][0]*$b->[0][$c]+$a->[$r][1]*$b->[1][$c]+$a->[$r][2]*$b->[2][$c]}0..2]}0..2]} sub mv{my($m,$v)=@_; map{$m->[$_][0]*$v->[0]+$m->[$_][1]*$v->[1]+$m->[$_][2]*$v->[2]}0..2}
sub eul{my($x,$y,$z)=map{$_*$K}@_; my($sx,$cx,$sy,$cy,$sz,$cz)=(sin$x,cos$x,sin$y,cos$y,sin$z,cos$z); [[$cy*$cz,$sx*$sy*$cz-$cx*$sz,$cx*$sy*$cz+$sx*$sz],[$cy*$sz,$sx*$sy*$sz+$cx*$cz,$cx*$sy*$sz-$sx*$cz],[-$sy,$sx*$cy,$cx*$cy]]}
sub fk{my($j,@only)=@_; my(%R,%T); for my $l(@only){my $r=eul(@$j[3*$l..3*$l+2]); if($l==1){$R{1}=$r;$T{1}=[map{$_*.01}@$j[0..2]]}else{my $p=$par{$l}; my @o=mv($R{$p},$pos{$l}); $T{$l}=[map{$T{$p}[$_]+$o[$_]}0..2]; $R{$l}=mm($R{$p},$r)}} (\%R,\%T)}
sub d2{my($a,$b)=@_; my $s=0; $s+=($a->[$_]-$b->[$_])**2 for 0..2; $s} sub nrm{my $l=sqrt($_[0]**2+$_[1]**2+$_[2]**2); map{$_/$l}@_}
sub climb{my($j,$vars,$cost)=@_; my $best=$cost->($j); my $step=3000; while($step>25){my $imp=0; for my $v(@$vars){for my $s($step,-$step){my $o=$j->[$v]; $j->[$v]+=$s; my $c=$cost->($j); if($c<$best-1e-6){$best=$c;$imp=1;last}else{$j->[$v]=$o}}} for(1..12){my @o=@$j; $j->[$_]+=(rand(2)-1)*$step for @$vars; my $c=$cost->($j); if($c<$best-1e-6){$best=$c;$imp=1}else{@$j=@o}} $step*=.6 unless $imp} $best}
srand(5); my @up=(1,9,10,11,12,13,14,15,16); my @legs=(1,2,3,4,5,6,7,8); my $w=.5; my @j=@b; @j[0..2]=(0,2350,0);
my $lean=.2; my($R0,$T0)=fk(\@b,@up);
# Chest straight ahead, leaning over the gun. Limb axes: X runs along the spine; find which one points ahead from the stance.
my @ax=sort{abs(${[mv($R0->{9},$b)]}[2])<=>abs(${[mv($R0->{9},$a)]}[2])}([0,1,0],[0,0,1]); my $fw=$ax[0]; my $sg=(mv($R0->{9},$fw))[2]>0?1:-1;
climb(\@j,[27..29],sub{my($R,$T)=fk($_[0],1,9); 100*(d2([mv($R->{9},[1,0,0])],[0,cos$lean,sin$lean])+d2([map{$_*$sg}mv($R->{9},$fw)],[0,-sin$lean,cos$lean]))});
my @k=@j; my $reg=sub{my($j,@v)=@_; my $c=0; $c+=(($j->[$_]-$k[$_])*$K)**2 for @v; $c};
# Looking down at the player
my @hx=sort{abs(${[mv($R0->{16},$b)]}[2])<=>abs(${[mv($R0->{16},$a)]}[2])}([0,1,0],[0,0,1]); my $hf=$hx[0]; my $hs=(mv($R0->{16},$hf))[2]>0?1:-1;
climb(\@j,[48..50],sub{my($R,$T)=fk($_[0],1,9,16); 100*(d2([mv($R->{16},[1,0,0])],[0,cos(.3),sin(.3)])+d2([map{$_*$hs}mv($R->{16},$hf)],[0,-sin(.3),cos(.3)]))});
my @res; for my $q([39,13,[-1.5,34.5,9.5]],[30,10,[2,34,15]]){my($v,$l,$at)=@$q; my $best=1e9; my @bj; for my $try(0..11){my @t=@j; if($try){$t[$_]+=(rand(2)-1)*14000 for $v..$v+8} my $c=sub{my($R,$T)=fk($_[0],1,9,$l,$l+1,$l+2); my @p=mv($R->{$l+2},[3.4,0,0]); my $e=$T->{$l+1}; my $in=$l==13?-$e->[0]:$e->[0];
 3*d2([map{$T->{$l+2}[$_]+$p[$_]}0..2],$at)+.6*($e->[1]-28)**2+.6*($in-11)**2+$w*$reg->($_[0],$v..$v+8)}; my $e=climb(\@t,[$v..$v+8],$c); if($e<$best){$best=$e;@bj=@t}} @j=@bj; push @res,$best}
my($Rb,$Tb)=fk(\@b,@legs); for my $q([5,[9..17],[4.5,5.5,10]],[8,[18..26],[-4.5,5.5,10]]){my($ft,$v,$t)=@$q; my $sx=$t->[0]>0?1:-1; my $best=1e9; my @bj; for my $try(0..11){my @t=@j; if($try){$t[$_]+=(rand(2)-1)*12000 for @$v} my $c=sub{my($R,$T)=fk($_[0],1,2,$ft-2,$ft-1,$ft); my $n=$T->{$ft-1};
 2*d2($T->{$ft},$t)+1.5*($n->[2]-10.5)**2+1.5*($n->[0]-$sx*5)**2+20*(d2([mv($R->{$ft},[1,0,0])],[mv($Rb->{$ft},[1,0,0])])+d2([mv($R->{$ft},[0,0,1])],[mv($Rb->{$ft},[0,0,1])]))}; my $e=climb(\@t,$v,$c); if($e<$best){$best=$e;@bj=@t}} @j=@bj; push @res,$best}
print STDERR "left over: @{[map{sprintf'%.1f',$_}@res]}\n"; print join(' ',map{my $x=int($_); $x-=65536 while $x>32767; $x+=65536 while $x<-32768; $x}@j),"\n";
