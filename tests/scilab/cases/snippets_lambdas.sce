// Each snippet runs on its own; errors are printed. Expected output: Scilab 2026.1.
mode(0)
mprintf("#> %s\n","f=#(x) -> (x+1)")
try
f=#(x) -> (x+1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","f(3)")
try
f(3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","typeof(f)")
try
typeof(f)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","type(f)")
try
type(f)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","disp(f)")
try
disp(f)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","k=5; g=#(a,b) -> (a*k+b);")
try
k=5; g=#(a,b) -> (a*k+b);
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","k=7; g(1,2)")
try
k=7; g(1,2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","h=#() -> (42); h()")
try
h=#() -> (42); h()
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","feval(1:3,#(t) -> (t^2))")
try
feval(1:3,#(t) -> (t^2))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","q=list(#(x) -> (x))")
try
q=list(#(x) -> (x))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","z=#(x) -> (disp(x)); z(3)")
try
z=#(x) -> (disp(x)); z(3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","u=#(x) -> (y=x*2; y+1); u(3)")
try
u=#(x) -> (y=x*2; y+1); u(3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","v=#(varargin) -> (size(varargin)); v(1,2,3)")
try
v=#(varargin) -> (size(varargin)); v(1,2,3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","f(1,2)")
try
f(1,2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=a1(x,n) | arguments | x | n = 10 | end | r=x*n; | endfunction")
try
function r=a1(x,n)
arguments
x
n = 10
end
r=x*n;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a1(2)")
try
a1(2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a1(2,3)")
try
a1(2,3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a1()")
try
a1()
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=a2(x,s) | arguments | x (1,1) double {mustBePositive} | s string {mustBeMember(s, [""a"" ""b""])} = ""a"" | end | r=x; disp(s) | endfunction")
try
function r=a2(x,s)
arguments
x (1,1) double {mustBePositive}
s string {mustBeMember(s, ["a" "b"])} = "a"
end
r=x; disp(s)
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a2(2)")
try
a2(2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a2(-2)")
try
a2(-2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a2([1 2])")
try
a2([1 2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a2(2,""c"")")
try
a2(2,"c")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a2(""t"")")
try
a2("t")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a2(int8(3))")
try
a2(int8(3))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a2(2,5)")
try
a2(2,5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=a3(x) | arguments | x {mustBeInteger, mustBeNonempty} | end | r=typeof(x); | endfunction")
try
function r=a3(x)
arguments
x {mustBeInteger, mustBeNonempty}
end
r=typeof(x);
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a3(1.5)")
try
a3(1.5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a3([])")
try
a3([])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a3(""r"")")
try
a3("r")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=a4(x) | arguments | x (:,3) int8 | end | r=typeof(x); | endfunction")
try
function r=a4(x)
arguments
x (:,3) int8
end
r=typeof(x);
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a4(ones(2,3))")
try
a4(ones(2,3))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a4(ones(2,2))")
try
a4(ones(2,2))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=a5(x,y) | arguments | x {mustBeA(x,[""double"" ""string""])} | y {mustBeEqualDims(y,x)} = x | end | r=y; | endfunction")
try
function r=a5(x,y)
arguments
x {mustBeA(x,["double" "string"])}
y {mustBeEqualDims(y,x)} = x
end
r=y;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a5(1)")
try
a5(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a5(%t)")
try
a5(%t)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a5([1 2],3)")
try
a5([1 2],3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
