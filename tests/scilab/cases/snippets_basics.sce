// Each snippet runs on its own; errors are printed. Expected output: Scilab 2026.1.
mode(0)
mprintf("#> %s\n","deff(""y=g(x)"",""y=x^2"")")
try
deff("y=g(x)","y=x^2")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","g(4)")
try
g(4)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","S=syslin(''c'',-1,1,1,0)")
try
S=syslin('c',-1,1,1,0)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[1,2, | 3,4]")
try
[1,2,
3,4]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=[1 -2]")
try
x=[1 -2]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=[1 - 2]")
try
x=[1 - 2]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=[1 -2 + 3]")
try
x=[1 -2 + 3]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=[1, 2 // c | 3]")
try
x=[1, 2 // c
3]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=[1 2 .. | 3]")
try
x=[1 2 ..
3]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=3 // comment")
try
x=3 // comment
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","if 0 then disp(""y""), else disp(""n""), end")
try
if 0 then disp("y"), else disp("n"), end
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","if [] then disp(""y""), else disp(""n""), end")
try
if [] then disp("y"), else disp("n"), end
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","if [1 1 0] then disp(""y""), else disp(""n""), end")
try
if [1 1 0] then disp("y"), else disp("n"), end
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","if ""a"" then disp(""y""), else disp(""n""), end")
try
if "a" then disp("y"), else disp("n"), end
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","i")
try
i
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","select 2, case 1 then disp(1), case 2 then disp(2), else disp(3), end")
try
select 2, case 1 then disp(1), case 2 then disp(2), else disp(3), end
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","select ""a"", case ""b"" then disp(1), case ""a"" then disp(2), else disp(3), end")
try
select "a", case "b" then disp(1), case "a" then disp(2), else disp(3), end
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","select 2, case {1,2} then disp(""in""), end")
try
select 2, case {1,2} then disp("in"), end
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","select 2, case [1,2] then disp(""in""), else disp(""no""), end")
try
select 2, case [1,2] then disp("in"), else disp("no"), end
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","switch 2, case 1, disp(1), case 2, disp(2), otherwise disp(3), end")
try
switch 2, case 1, disp(1), case 2, disp(2), otherwise disp(3), end
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","try, error(""boom""), catch, disp(lasterror()), end")
try
try, error("boom"), catch, disp(lasterror()), end
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","try, error(""boom""), catch e, disp(e), end")
try
try, error("boom"), catch e, disp(e), end
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","try, error(123,""boom""), catch, [m,n]=lasterror(), end")
try
try, error(123,"boom"), catch, [m,n]=lasterror(), end
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","error(""abc"")")
try
error("abc")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","error(""abc %d"",3)")
try
error("abc %d",3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","error(42)")
try
error(42)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","error(""id"",""msg"")")
try
error("id","msg")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","undefinedf(3)")
try
undefinedf(3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[a,b]=ff2(3)")
try
[a,b]=ff2(3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function varargout=v1(varargin), [lhs,rhs]=argn(); mprintf(""%d %d\n"",lhs,rhs); for i=1:lhs, varargout(i)=i; end; endfunction")
try
function varargout=v1(varargin), [lhs,rhs]=argn(); mprintf("%d %d\n",lhs,rhs); for i=1:lhs, varargout(i)=i; end; endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","v1(1,2)")
try
v1(1,2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[a,b]=v1(1)")
try
[a,b]=v1(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","v1()")
try
v1()
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=v2(a,b), if ~exists(""b"",""local"") then b=5; end; r=a+b; endfunction")
try
function r=v2(a,b), if ~exists("b","local") then b=5; end; r=a+b; endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","v2(1)")
try
v2(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","v2(1,2)")
try
v2(1,2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","v2(b=3,a=1)")
try
v2(b=3,a=1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","v2(1,2,3)")
try
v2(1,2,3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[q,w]=v2(1)")
try
[q,w]=v2(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function v3(), x=77, endfunction")
try
function v3(), x=77, endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","v3()")
try
v3()
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function v4(), mode(0); x=77, endfunction")
try
function v4(), mode(0); x=77, endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","v4()")
try
v4()
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x")
try
x
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=v5(), r=xouter+1; xouter=100; endfunction")
try
function r=v5(), r=xouter+1; xouter=100; endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","xouter=5; v5()")
try
xouter=5; v5()
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","xouter")
try
xouter
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function v6(), global GG; GG=GG+1; endfunction")
try
function v6(), global GG; GG=GG+1; endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","global GG; GG=1; v6(); GG")
try
global GG; GG=1; v6(); GG
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=v7(n), if n<=1 then r=1; return; end; r=n*v7(n-1); endfunction")
try
function r=v7(n), if n<=1 then r=1; return; end; r=n*v7(n-1); endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","v7(5)")
try
v7(5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function [a,b]=v8(), a=1; b=2; endfunction")
try
function [a,b]=v8(), a=1; b=2; endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","v8()")
try
v8()
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[a,b]=v8()")
try
[a,b]=v8()
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[a]=v8()")
try
[a]=v8()
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=v8()")
try
x=v8()
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=v9(), r2=1; endfunction")
try
function r=v9(), r2=1; endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","v9()")
try
v9()
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=v9()")
try
x=v9()
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=v10(f,x), r=f(x); endfunction")
try
function r=v10(f,x), r=f(x); endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","v10(sin,1)")
try
v10(sin,1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","v10(g,3)")
try
v10(g,3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","feval(1:3,sin)")
try
feval(1:3,sin)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a.b=1; a.b")
try
a.b=1; a.b
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a.b(3)=5")
try
a.b(3)=5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a.c.d=""x""")
try
a.c.d="x"
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a(""b"")")
try
a("b")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","isfield(a,""b"")")
try
isfield(a,"b")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","fieldnames(a)")
try
fieldnames(a)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","l=list(1,2,3); l(2)=null()")
try
l=list(1,2,3); l(2)=null()
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","l(0)=9")
try
l(0)=9
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","l($+1)=""z""")
try
l($+1)="z"
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","l(2)")
try
l(2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","l(1:2)")
try
l(1:2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[p,q]=l(1:2)")
try
[p,q]=l(1:2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","lstcat(l,5)")
try
lstcat(l,5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","size(l)")
try
size(l)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","length(l)")
try
length(l)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","c={1,""a""}; c{2}")
try
c={1,"a"}; c{2}
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","c{1}=5")
try
c{1}=5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","c(1)")
try
c(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","c(2)={7}")
try
c(2)={7}
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","z=evstr(""1+2"")")
try
z=evstr("1+2")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","execstr(""zz=4"")")
try
execstr("zz=4")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","zz")
try
zz
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string(1.5)")
try
string(1.5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string([1 2;3 4])")
try
string([1 2;3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string(%pi)")
try
string(%pi)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string(1e10)")
try
string(1e10)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string(%t)")
try
string(%t)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string(1+2*%i)")
try
string(1+2*%i)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string(""a"")")
try
string("a")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string(int8(5))")
try
string(int8(5))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string([])")
try
string([])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string(1e-10)")
try
string(1e-10)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string(100000)")
try
string(100000)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string(123456789)")
try
string(123456789)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string(0.1+0.2)")
try
string(0.1+0.2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string(%s+1)")
try
string(%s+1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string(-0.5)")
try
string(-0.5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
