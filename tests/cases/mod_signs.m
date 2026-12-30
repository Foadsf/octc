% mod and rem: signs of zero, Inf, zero divisors, integer classes
for f={@mod,@rem}, for g={@double,@single}, x=g{1}([-4 4 -4 4 0 -0 0 -0 -.3 .3 2 -2 -2 5 0 -0 -Inf 3 -3 3 -3]); y=g{1}([2 2 -2 -2 2 2 -2 -2 .1 -.1 2 -2 2 0 0 0 2 Inf Inf -Inf -Inf]); r=f{1}(x,y); printf("%g ",r); printf("| "); printf("%g ",1./r); printf("\n.\n"); end, end
printf("[%5s|%s|%-5s|%s|%5.1s|%s|%s]\n.\n",Inf,Inf,NaN,-Inf,Inf,3.5,pi); printf("[%s]\n.\n",[72 105 Inf]); printf("[%d %s]\n.\n",1,Inf); printf("[%s|%5s]\n.\n",1e10,2.5); printf("[%s %s]\n.\n","a",NaN); printf("[%c|%c]\n.\n",Inf,3.5); x=num2str(Inf), x=sprintf("%s",NaN), y=int32(7); printf("[%s|%5s|%+s]\n.\n",single(2.5),-1,2.5);
for q={NaN,[1 NaN],single(NaN),true,5}, for r={0,1,[0 1],true,int8(3)}, try, printf("%d",q{1}|r{1}); catch e, printf("%s",e.message); end, printf(","); try, printf("%d",r{1}&q{1}); catch e, printf("%s",e.message); end, printf("\n.\n"); end, end
x=int32([5 -5 0 7 -7]); y=int32([0 0 0 3 3]); disp(mod(x,y)), disp(rem(x,y)), disp(rem(5,int8(0))), disp(mod(int8(-7),3)), disp(rem(uint8(7),2.6)), disp(mod(-7.5,int16(3)))
disp([mod(single(.3),single(.1)) mod(single(5),.2) mod(5,single(.7))])
