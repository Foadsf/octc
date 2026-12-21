// Each snippet runs on its own; errors are printed. Expected output: Scilab 2026.1.
mode(0)
mprintf("#> %s\n","function r=f1(x) | function y=h(z) |   y=z+1; | endfunction | r=h(x); | endfunction")
try
function r=f1(x)
function y=h(z)
  y=z+1;
endfunction
r=h(x);
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=f2(x) | function y=h(z) |   y=z*10; | endfunction | r=h(x); | endfunction")
try
function r=f2(x)
function y=h(z)
  y=z*10;
endfunction
r=h(x);
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","f1(1)")
try
f1(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","f2(1)")
try
f2(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","f1(1)")
try
f1(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=f3(x) | deff(""y=u(t)"",""y=t+x""); a=u(1); | deff(""y=u(t)"",""y=t*x""); r=[a u(4)]; | endfunction")
try
function r=f3(x)
deff("y=u(t)","y=t+x"); a=u(1);
deff("y=u(t)","y=t*x"); r=[a u(4)];
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","deff(""y=u(t)"",""y=t^2""); u(3)")
try
deff("y=u(t)","y=t^2"); u(3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=f4(n) | function y=fact(k) |  if k<=1 then y=1; else y=k*fact(k-1); end | endfunction | r=fact(n); | endfunction")
try
function r=f4(n)
function y=fact(k)
 if k<=1 then y=1; else y=k*fact(k-1); end
endfunction
r=fact(n);
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","f4(5)")
try
f4(5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=f5(n) | function varargout=mm(k) |  varargout=list(k,k+1); | endfunction | [a,b]=mm(n); r=[a b]; | endfunction")
try
function r=f5(n)
function varargout=mm(k)
 varargout=list(k,k+1);
endfunction
[a,b]=mm(n); r=[a b];
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","f5(5)")
try
f5(5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=f6() | function y=bad(k) |  y=k+undefinedvar; | endfunction | r=bad(1); | endfunction")
try
function r=f6()
function y=bad(k)
 y=k+undefinedvar;
endfunction
r=bad(1);
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","f6()")
try
f6()
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function f=mk(n) | function y=ad(k) |  y=k+1; | endfunction | f=ad; | endfunction")
try
function f=mk(n)
function y=ad(k)
 y=k+1;
endfunction
f=ad;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","g=mk(1); g(2)")
try
g=mk(1); g(2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","typeof(g)")
try
typeof(g)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","fact(3)")
try
fact(3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=5; function r=cb(), r=x*2; endfunction, cb()")
try
x=5; function r=cb(), r=x*2; endfunction, cb()
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","fd=deff(""y=q(x)"",""y=x+7"")")
try
fd=deff("y=q(x)","y=x+7")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","window(""kr"",5,4)")
try
window("kr",5,4)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","S=syslin(""c"",[1 2;3 4],[1;0],[0 1]);[a,b,c,d]=abcd(S)")
try
S=syslin("c",[1 2;3 4],[1;0],[0 1]);[a,b,c,d]=abcd(S)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","nanmean([%nan %nan])")
try
nanmean([%nan %nan])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","nansum([%nan %nan])")
try
nansum([%nan %nan])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","nanmedian([%nan %nan])")
try
nanmedian([%nan %nan])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
