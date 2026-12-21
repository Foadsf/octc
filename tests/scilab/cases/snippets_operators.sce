// Each snippet runs on its own; errors are printed. Expected output: Scilab 2026.1.
mode(0)
mprintf("#> %s\n","~2==1")
try
~2==1
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","~1==0")
try
~1==0
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","2^3^2")
try
2^3^2
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","-2^2")
try
-2^2
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","2^-1^2")
try
2^-1^2
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=''x''")
try
a='x'
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a=[1 2]'';a''")
try
a=[1 2]';a'
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[a'' a'']")
try
[a' a']
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","1:3+1")
try
1:3+1
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","1:3==1:3")
try
1:3==1:3
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","%t&%f|%t")
try
%t&%f|%t
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","3>2>1")
try
3>2>1
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","-[1 2]''")
try
-[1 2]'
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","a.b=2; a.b''")
try
a.b=2; a.b'
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","~[1 0]")
try
~[1 0]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[]+1")
try
[]+1
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[]*2")
try
[]*2
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[]==[]")
try
[]==[]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[]==1")
try
[]==1
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[1 2 3]^2")
try
[1 2 3]^2
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","2^[1 2]")
try
2^[1 2]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[1 2]^[1 2]")
try
[1 2]^[1 2]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","""a""<""b""")
try
"a"<"b"
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","""a""+1")
try
"a"+1
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","%t==1")
try
%t==1
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","""1""==1")
try
"1"==1
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","list(1)==list(1)")
try
list(1)==list(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","list(1,2)==list(1,3)")
try
list(1,2)==list(1,3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","struct(""a"",1)==struct(""a"",1)")
try
struct("a",1)==struct("a",1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","{1}=={1}")
try
{1}=={1}
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","%s==%s")
try
%s==%s
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","%i==%i")
try
%i==%i
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","%i<1")
try
%i<1
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","5&3")
try
5&3
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","5|0")
try
5|0
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","int8(5)&int8(3)")
try
int8(5)&int8(3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","int8(5)*int16(3)")
try
int8(5)*int16(3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","int8(5)+uint8(3)")
try
int8(5)+uint8(3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","uint8(200)+int8(100)")
try
uint8(200)+int8(100)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","int32(5)/2")
try
int32(5)/2
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","5/int32(2)")
try
5/int32(2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","int32(5)^2")
try
int32(5)^2
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","int8([1 2 3])*2.7")
try
int8([1 2 3])*2.7
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","-int8(-128)")
try
-int8(-128)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","int32(7.9)")
try
int32(7.9)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","int8(200)")
try
int8(200)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","uint8(-1)")
try
uint8(-1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","int32(%nan)")
try
int32(%nan)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","double(int8(5))/2")
try
double(int8(5))/2
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","int8(5)==5")
try
int8(5)==5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","int8(5)>4.5")
try
int8(5)>4.5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","~int8(5)")
try
~int8(5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[int8(1) int16(2)]")
try
[int8(1) int16(2)]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[1 ""a""]")
try
[1 "a"]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[%t 1]")
try
[%t 1]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[%t %s]")
try
[%t %s]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[""a"";1]")
try
["a";1]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[1 2;3]")
try
[1 2;3]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[1 2 3](2)")
try
[1 2 3](2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=1:5; x(2:3)=[]")
try
x=1:5; x(2:3)=[]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x(:)=7")
try
x(:)=7
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x(2)=""a""")
try
x(2)="a"
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=[];x(3)=1")
try
x=[];x(3)=1
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=[];x(2,3)=1")
try
x=[];x(2,3)=1
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=[];x(:,1)=[1;2]")
try
x=[];x(:,1)=[1;2]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=1:3;x(5)")
try
x=1:3;x(5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=eye(2,2);x(3)")
try
x=eye(2,2);x(3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x(1,:)")
try
x(1,:)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x(:,1)")
try
x(:,1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x(1,$)")
try
x(1,$)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x($,$)=9")
try
x($,$)=9
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x(:)")
try
x(:)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x([1 2],:)=[]")
try
x([1 2],:)=[]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=eye(2,2);x(:,:)=5")
try
x=eye(2,2);x(:,:)=5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=1:3;x([1 3])=[7 8]")
try
x=1:3;x([1 3])=[7 8]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=1:3;x([1 3])=7")
try
x=1:3;x([1 3])=7
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x([%f %t %f])=0")
try
x([%f %t %f])=0
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=1:3;x(1:2)=[1 2 3]")
try
x=1:3;x(1:2)=[1 2 3]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","for i=1:3, end, i")
try
for i=1:3, end, i
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","clear i; for i=[], end; isdef(""i"")")
try
clear i; for i=[], end; isdef("i")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","clear i; for i=1:0, end; isdef(""i"")")
try
clear i; for i=1:0, end; isdef("i")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=""abc"";x(1)")
try
x="abc";x(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=[""a"" ""b"";""c"" ""d""];x(:,1)")
try
x=["a" "b";"c" "d"];x(:,1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x(2,:)=[]")
try
x(2,:)=[]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=[""a"" ""b""]; x($+1)=""z""")
try
x=["a" "b"]; x($+1)="z"
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x==[""a"" ""b"" ""q""]")
try
x==["a" "b" "q"]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","s=struct(""a"",1);s(3).a=2;size(s)")
try
s=struct("a",1);s(3).a=2;size(s)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","s(3)")
try
s(3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","s.a")
try
s.a
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","s(2).a")
try
s(2).a
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","s=struct(""a"",1);s.b.c(3)=4")
try
s=struct("a",1);s.b.c(3)=4
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","s.b.c")
try
s.b.c
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","s(""a"")=5")
try
s("a")=5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
