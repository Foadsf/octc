// Each snippet runs on its own; errors are printed. Expected output: Scilab 2026.1.
mode(0)
mprintf("#> %s\n","acoth(2)")
try
acoth(2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","acsc(2)")
try
acsc(2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","acsch(2)")
try
acsch(2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","asec(2)")
try
asec(2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","asech(0.5)")
try
asech(0.5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","cosm([1 2;3 4])")
try
cosm([1 2;3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","sinm([1 2;3 4])")
try
sinm([1 2;3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","nansum([1 %nan;2 3])")
try
nansum([1 %nan;2 3])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","nansum([1 %nan;2 3],""r"")")
try
nansum([1 %nan;2 3],"r")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","nansum([1 %nan;%nan %nan],""c"")")
try
nansum([1 %nan;%nan %nan],"c")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","nanmean([1 %nan;2 3],""r"")")
try
nanmean([1 %nan;2 3],"r")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","nanmean([1 %nan;2 3])")
try
nanmean([1 %nan;2 3])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","nanmedian([1 %nan 5 2 3])")
try
nanmedian([1 %nan 5 2 3])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","nanstdev([1 %nan 5 2 3])")
try
nanstdev([1 %nan 5 2 3])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[m,k]=nanmax([1 %nan 5 2 3])")
try
[m,k]=nanmax([1 %nan 5 2 3])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[m,k]=nanmin([1 %nan;0 7],""r"")")
try
[m,k]=nanmin([1 %nan;0 7],"r")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","meanf([1 2 3],[1 1 2])")
try
meanf([1 2 3],[1 1 2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","moment([1 2 3 4],2)")
try
moment([1 2 3 4],2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","cmoment([1 2 3 5],3)")
try
cmoment([1 2 3 5],3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","cmoment([1 2;3 5;4 4],2,""r"")")
try
cmoment([1 2;3 5;4 4],2,"r")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mvvacov([1 2;3 5;4 4])")
try
mvvacov([1 2;3 5;4 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","regress([1 2 3 4],[2.1 3.9 6.2 7.8])")
try
regress([1 2 3 4],[2.1 3.9 6.2 7.8])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[f,e]=frexp([0.3 5 0 -12])")
try
[f,e]=frexp([0.3 5 0 -12])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","erfcx([0.5 1 5 20])")
try
erfcx([0.5 1 5 20])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","besselj(0,1)")
try
besselj(0,1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","besselj(0:3,[0.5;2;10])")
try
besselj(0:3,[0.5;2;10])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","besselj(0.5,[0.1 1 10 30])")
try
besselj(0.5,[0.1 1 10 30])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","bessely(0,[0.1 1 10])")
try
bessely(0,[0.1 1 10])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","bessely(1.5,[0.1 1 10])")
try
bessely(1.5,[0.1 1 10])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","besseli(0,[0.1 1 10])")
try
besseli(0,[0.1 1 10])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","besseli(0.5,[0.1 1 10])")
try
besseli(0.5,[0.1 1 10])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","besselk(0,[0.1 1 10])")
try
besselk(0,[0.1 1 10])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","besselk(1.5,[0.1 1 10])")
try
besselk(1.5,[0.1 1 10])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","besselj(2,-3)")
try
besselj(2,-3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","legendre(2,0,[0.1 0.5])")
try
legendre(2,0,[0.1 0.5])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","legendre(3,1,[0.1 0.5])")
try
legendre(3,1,[0.1 0.5])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","legendre(3,2,0.3,""norm"")")
try
legendre(3,2,0.3,"norm")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","c=xcorr([1 2 3 4],2,""coeff"")")
try
c=xcorr([1 2 3 4],2,"coeff")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","c=xcov([1 2 3 4])")
try
c=xcov([1 2 3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","sylv([1 2;3 4],[5 0;1 6],[1 0;0 1],""c"")")
try
sylv([1 2;3 4],[5 0;1 6],[1 0;0 1],"c")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","sylv([1 2;3 4],[5 0;1 6],[1 0;0 1],""d"")")
try
sylv([1 2;3 4],[5 0;1 6],[1 0;0 1],"d")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","lyap([-1 2;0 -3],-eye(2,2),""c"")")
try
lyap([-1 2;0 -3],-eye(2,2),"c")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","lyap([0.1 0.2;0 0.3],-eye(2,2),""d"")")
try
lyap([0.1 0.2;0 0.3],-eye(2,2),"d")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","A=[0 1;0 0];B=[0;1];Q=eye(2,2);X=riccati(A,B*B'',Q,""c"")")
try
A=[0 1;0 0];B=[0;1];Q=eye(2,2);X=riccati(A,B*B',Q,"c")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","P=syslin(""c"",A,B,[1 0;0 1;0 0],[0;0;1]);[K,X]=lqr(P)")
try
P=syslin("c",A,B,[1 0;0 1;0 0],[0;0;1]);[K,X]=lqr(P)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","P=syslin(""c"",A,B,eye(2,2));[K,X]=lqr(P,diag([4 1]),2)")
try
P=syslin("c",A,B,eye(2,2));[K,X]=lqr(P,diag([4 1]),2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","Pd=syslin(0.1,[1 0.1;0 1],[0.005;0.1],eye(2,2));[K,X]=lqr(Pd,eye(2,2),1)")
try
Pd=syslin(0.1,[1 0.1;0 1],[0.005;0.1],eye(2,2));[K,X]=lqr(Pd,eye(2,2),1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","G=ctr_gram([-1 0;1 -2],[1;0])")
try
G=ctr_gram([-1 0;1 -2],[1;0])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","G=obs_gram([-1 0;1 -2],[1 1])")
try
G=obs_gram([-1 0;1 -2],[1 1])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","n=contr([1 2;0 3],[1;1])")
try
n=contr([1 2;0 3],[1;1])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[n,U]=contr([1 0;0 1],[1;1]); n")
try
[n,U]=contr([1 0;0 1],[1;1]); n
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","S=ss2ss(syslin(""c"",[1 2;3 4],[1;0],[0 1]),[1 1;0 1])")
try
S=ss2ss(syslin("c",[1 2;3 4],[1;0],[0 1]),[1 1;0 1])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","s=%s;h=syslin(""c"",10/(s*(s+2)*(s+5)));g_margin(h)")
try
s=%s;h=syslin("c",10/(s*(s+2)*(s+5)));g_margin(h)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[g,fr]=g_margin(h)")
try
[g,fr]=g_margin(h)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[p,fr]=p_margin(h)")
try
[p,fr]=p_margin(h)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
