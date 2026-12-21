// Each snippet runs on its own; errors are printed. Expected output: Scilab 2026.1.
mode(0)
mprintf("#> %s\n","s.zz")
try
s.zz
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","isempty(struct())")
try
isempty(struct())
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","s=struct();s.x=1")
try
s=struct();s.x=1
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","l=list();l(3)=1")
try
l=list();l(3)=1
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","l(2)")
try
l(2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","l=list(1,2);l.x")
try
l=list(1,2);l.x
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","l=list(1,list(2,3));l(2)(1)")
try
l=list(1,list(2,3));l(2)(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","l(2)(1)=99")
try
l(2)(1)=99
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[a,b,c]=l(:)")
try
[a,b,c]=l(:)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","l=list(1,2);for x=l,x,end")
try
l=list(1,2);for x=l,x,end
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","c=cell(1,2);c{1}=1;c{2}=""a"";c")
try
c=cell(1,2);c{1}=1;c{2}="a";c
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","c{3}=5")
try
c{3}=5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","c(2)=[]")
try
c(2)=[]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","size(cell(2,3))")
try
size(cell(2,3))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","c={1,2;3,4};c{2,1}")
try
c={1,2;3,4};c{2,1}
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","c{:,1}")
try
c{:,1}
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","c(:,1)")
try
c(:,1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","f=sin;f(0)")
try
f=sin;f(0)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","fs=list(sin,cos);fs(2)(0)")
try
fs=list(sin,cos);fs(2)(0)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","deff(""[a,b]=ff(x,y)"",[""a=x+y"";""b=x-y""]);[p,q]=ff(5,3)")
try
deff("[a,b]=ff(x,y)",["a=x+y";"b=x-y"]);[p,q]=ff(5,3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","execstr(""a=5;b=6"");a+b")
try
execstr("a=5;b=6");a+b
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","execstr(""q1=1"")")
try
execstr("q1=1")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","execstr(""q1"")")
try
execstr("q1")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","evstr(""a+b"")")
try
evstr("a+b")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","t=tlist([""foo"",""x"",""y""],1,2);t.x")
try
t=tlist(["foo","x","y"],1,2);t.x
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","t.x=5;t")
try
t.x=5;t
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","t(2)")
try
t(2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","t(1)")
try
t(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","t($)")
try
t($)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","p=1+2*%s+3*%s^2;p(1)")
try
p=1+2*%s+3*%s^2;p(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","p=[%s 1+%s];p(2)")
try
p=[%s 1+%s];p(2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","p''*p")
try
p'*p
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","%s^0")
try
%s^0
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","(1+%s)^3")
try
(1+%s)^3
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","(1+%s)*(1-%s)")
try
(1+%s)*(1-%s)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","%s*[1 2;3 4]")
try
%s*[1 2;3 4]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","%s+[1 2]")
try
%s+[1 2]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[%s;%s^2]+1")
try
[%s;%s^2]+1
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","(%s^2-1)/(%s-1)")
try
(%s^2-1)/(%s-1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","p=%s^2+3*%s+2;roots(p)")
try
p=%s^2+3*%s+2;roots(p)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","varn(p)")
try
varn(p)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","poly([1 2;3 4],""x"")")
try
poly([1 2;3 4],"x")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","det([%s 1;1 %s])")
try
det([%s 1;1 %s])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","inv([%s 1;0 1])")
try
inv([%s 1;0 1])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","h=(%s+1)/(%s+2);h.num")
try
h=(%s+1)/(%s+2);h.num
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","h.den")
try
h.den
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","numer(h)")
try
numer(h)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","h*h")
try
h*h
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","h+1")
try
h+1
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","h-h")
try
h-h
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","h/h")
try
h/h
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","1/h")
try
1/h
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","h^2")
try
h^2
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","h''")
try
h'
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[h;h]")
try
[h;h]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","horner(h,2)")
try
horner(h,2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","h==h")
try
h==h
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","simp(h)")
try
simp(h)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","warning(""careful"")")
try
warning("careful")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","1/0;")
try
1/0;
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","abort_test=1")
try
abort_test=1
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","exists(""a"",""local"")")
try
exists("a","local")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","%pi*2")
try
%pi*2
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","disp(%pi,""x"")")
try
disp(%pi,"x")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=1;clear a;isdef(""a"")")
try
a=1;clear a;isdef("a")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=k1(x), r=x*2, x=5, endfunction; k1(3)")
try
function r=k1(x), r=x*2, x=5, endfunction; k1(3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function k2(x), disp(argn(2)), endfunction; k2(), k2(1)")
try
function k2(x), disp(argn(2)), endfunction; k2(), k2(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=k3(varargin), r=length(varargin), endfunction; k3(1,2,3), k3()")
try
function r=k3(varargin), r=length(varargin), endfunction; k3(1,2,3), k3()
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=k4(varargin), r=varargin(1)+varargin($), endfunction; k4(1,2,3)")
try
function r=k4(varargin), r=varargin(1)+varargin($), endfunction; k4(1,2,3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=k5(varargin), r=k4(varargin(:)), endfunction; k5(4,5)")
try
function r=k5(varargin), r=k4(varargin(:)), endfunction; k5(4,5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function [r,s]=k6(), r=1, endfunction; k6()")
try
function [r,s]=k6(), r=1, endfunction; k6()
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[a,b]=k6()")
try
[a,b]=k6()
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function k7(), error(""bad thing""), endfunction; k7()")
try
function k7(), error("bad thing"), endfunction; k7()
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=3; if x==3 then, y=""three"", end")
try
x=3; if x==3 then, y="three", end
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","if x>2 & x<5, disp(""in""), end")
try
if x>2 & x<5, disp("in"), end
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","while %t, x=x-1; if x<0 break, end, end, x")
try
while %t, x=x-1; if x<0 break, end, end, x
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","select x, case -1, disp(""m1""), end")
try
select x, case -1, disp("m1"), end
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1,2,3 | 4,5,6]")
try
a=[1,2,3
4,5,6]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1 +2]")
try
a=[1 +2]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1 + 2]")
try
a=[1 + 2]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[a(1,:) 5]")
try
a=[a(1,:) 5]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1 2]''")
try
a=[1 2]'
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1 -2]''")
try
a=[1 -2]'
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b=[""a"" ''b'']")
try
b=["a" 'b']
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b=[''a'' ''b'']")
try
b=['a' 'b']
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b=[a'' a'']")
try
b=[a' a']
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b=[a'',a'']")
try
b=[a',a']
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
