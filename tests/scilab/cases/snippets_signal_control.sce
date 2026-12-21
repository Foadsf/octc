// Each snippet runs on its own; errors are printed. Expected output: Scilab 2026.1.
mode(0)
mprintf("#> %s\n","Q=[2 0;0 2];p=[-2;-5];C=[1 2;-1 2;-1 -2];b=[6;2;2];")
try
Q=[2 0;0 2];p=[-2;-5];C=[1 2;-1 2;-1 -2];b=[6;2;2];
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","f")
try
f
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[x,iact,iter,f]=qp_solve([4 -2;-2 4],[6;0],[1 1;1 -1],[2;0],1);x")
try
[x,iact,iter,f]=qp_solve([4 -2;-2 4],[6;0],[1 1;1 -1],[2;0],1);x
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","f")
try
f
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[x,lagr]=qld(Q,p,C,b,[0;0],[10;10],0)")
try
[x,lagr]=qld(Q,p,C,b,[0;0],[10;10],0)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","deff(""y=ff(z)"",""y=z^2"");intc(0,1+%i,ff)")
try
deff("y=ff(z)","y=z^2");intc(0,1+%i,ff)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","deff(""y=fg(z)"",""y=1/z"");clean(intl(0,2*%pi,0,1,fg))")
try
deff("y=fg(z)","y=1/z");clean(intl(0,2*%pi,0,1,fg))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","X=[0 0;1 1;1 0];Y=[0 0;0 1;1 1];deff(""z=h(x,y)"",""z=cos(x+y)"");I=int2d(X,Y,h)")
try
X=[0 0;1 1;1 0];Y=[0 0;0 1;1 1];deff("z=h(x,y)","z=cos(x+y)");I=int2d(X,Y,h)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","linear_interpn([0.5 1.5 4],0:2,[1 3 2])")
try
linear_interpn([0.5 1.5 4],0:2,[1 3 2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","linear_interpn([0.5 1.5 4],0:2,[1 3 2],""C0"")")
try
linear_interpn([0.5 1.5 4],0:2,[1 3 2],"C0")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","linear_interpn(0.5,0.25,0:1,0:1,[1 2;3 4])")
try
linear_interpn(0.5,0.25,0:1,0:1,[1 2;3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","linear_interpn([-1 4.5],0:2,[1 3 1],""periodic"")")
try
linear_interpn([-1 4.5],0:2,[1 3 1],"periodic")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","buttmag(3,2,[1 2 4])")
try
buttmag(3,2,[1 2 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","cheb1mag(3,2,0.5,[1 2 4])")
try
cheb1mag(3,2,0.5,[1 2 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[pols,gain]=zpbutt(3,2)")
try
[pols,gain]=zpbutt(3,2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[pols,gain]=zpch1(4,0.5,2)")
try
[pols,gain]=zpch1(4,0.5,2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[hs,p,z,g]=analpf(2,""butt"",[0 0],3);hs")
try
[hs,p,z,g]=analpf(2,"butt",[0 0],3);hs
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","g")
try
g
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","hs=analpf(3,""cheb1"",[0.1 0],1)")
try
hs=analpf(3,"cheb1",[0.1 0],1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","hz=iir(3,""lp"",""butt"",[0.1 0],[0 0])")
try
hz=iir(3,"lp","butt",[0.1 0],[0 0])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","hz=iir(2,""hp"",""butt"",[0.2 0],[0 0])")
try
hz=iir(2,"hp","butt",[0.2 0],[0 0])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","hz=iir(3,""lp"",""cheb1"",[0.1 0],[0.1 0])")
try
hz=iir(3,"lp","cheb1",[0.1 0],[0.1 0])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[hz,p,z,g]=iir(2,""lp"",""butt"",[0.1 0],[0 0]);p")
try
[hz,p,z,g]=iir(2,"lp","butt",[0.1 0],[0 0]);p
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","z")
try
z
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","g")
try
g
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","wft=wfir(""lp"",5,[0.2 0],""hm"",[0 0])")
try
wft=wfir("lp",5,[0.2 0],"hm",[0 0])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","wft=wfir(""bp"",7,[0.1 0.3],""re"",[0 0])")
try
wft=wfir("bp",7,[0.1 0.3],"re",[0 0])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","wft=wfir(""hp"",5,[0.2 0],""hn"",[0 0])")
try
wft=wfir("hp",5,[0.2 0],"hn",[0 0])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","wft=wfir(""sb"",5,[0.1 0.3],""kr"",[4 0])")
try
wft=wfir("sb",5,[0.1 0.3],"kr",[4 0])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[xm,fr]=frmag([1 2 1],4)")
try
[xm,fr]=frmag([1 2 1],4)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[xm,fr]=frmag(%z+1,%z-0.5,3)")
try
[xm,fr]=frmag(%z+1,%z-0.5,3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[U,c]=givens(3,4)")
try
[U,c]=givens(3,4)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","givens([1;2])")
try
givens([1;2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","householder([1;2;2],[1;0;0])")
try
householder([1;2;2],[1;0;0])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","testmatrix(""magi"",3)")
try
testmatrix("magi",3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","testmatrix(""magi"",4)")
try
testmatrix("magi",4)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","testmatrix(""magi"",6)")
try
testmatrix("magi",6)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","testmatrix(""frank"",4)")
try
testmatrix("frank",4)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","testmatrix(""hilb"",3)")
try
testmatrix("hilb",3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","testmatrix(""magi"",5)")
try
testmatrix("magi",5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","etime([2020 1 2 0 0 5],[2020 1 1 23 59 0])")
try
etime([2020 1 2 0 0 5],[2020 1 1 23 59 0])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","y=ode_discrete(1,0,0:3,deff(""y=fd(k,x)"",""y=x*2+k""))")
try
y=ode_discrete(1,0,0:3,deff("y=fd(k,x)","y=x*2+k"))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","deff(""y=fd(k,x)"",""y=x*2+k"");y=ode_discrete(1,0,0:3,fd)")
try
deff("y=fd(k,x)","y=x*2+k");y=ode_discrete(1,0,0:3,fd)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
