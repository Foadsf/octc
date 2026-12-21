// Each snippet runs on its own; errors are printed. Expected output: Scilab 2026.1.
mode(0)
mprintf("#> %s\n","$")
try
$
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=$; x=1:5; x(a)")
try
a=$; x=1:5; x(a)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x(a-1)")
try
x(a-1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","typeof($)")
try
typeof($)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","l=$-1; x(l)")
try
l=$-1; x(l)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","1:$")
try
1:$
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x(1:a)")
try
x(1:a)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","i=:; typeof(i)")
try
i=:; typeof(i)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x(i)")
try
x(i)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=rr(x), r=x; return r, endfunction")
try
function r=rr(x), r=x; return r, endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","rr(4)")
try
rr(4)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","1 < = 2")
try
1 < = 2
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","3 > = 5")
try
3 > = 5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","if %f | %t then disp(""1""), end")
try
if %f | %t then disp("1"), end
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","if %t || error(""x"") then disp(""2""), end")
try
if %t || error("x") then disp("2"), end
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","%f && error(""x"")")
try
%f && error("x")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[%t %f] && %t")
try
[%t %f] && %t
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[%t %t] || %f")
try
[%t %t] || %f
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1;;b=2")
try
a=1;;b=2
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1,;b=2")
try
a=1,;b=2
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x.a=3; x.a")
try
x.a=3; x.a
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=1; x.b=3")
try
x=1; x.b=3
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","if 1 disp(""a""), end")
try
if 1 disp("a"), end
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","for k=1:2 disp(k), end")
try
for k=1:2 disp(k), end
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","/* block comment */ 3")
try
/* block comment */ 3
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a = [1, 2, /* in */ 3]")
try
a = [1, 2, /* in */ 3]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","%s.a")
try
%s.a
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=5 // c")
try
x=5 // c
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[1 2 3](2)")
try
[1 2 3](2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","""abc""(1)")
try
"abc"(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","(1:3)(2)")
try
(1:3)(2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","~isempty([1])")
try
~isempty([1])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","1:3''")
try
1:3'
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[1,2]''*2")
try
[1,2]'*2
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","-2^0.5")
try
-2^0.5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","2^-1")
try
2^-1
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a.''")
try
a.'
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","1e3")
try
1e3
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n",".5")
try
.5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","1.e2")
try
1.e2
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","1d2")
try
1d2
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","%pi*2")
try
%pi*2
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[1 -1]")
try
[1 -1]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[a -1]")
try
[a -1]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[a - 1]")
try
[a - 1]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[a'' a'']")
try
[a' a']
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[1 - 1]")
try
[1 - 1]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=[1 | 2]")
try
x=[1
2]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
