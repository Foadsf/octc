// Each snippet runs on its own; errors are printed. Expected output: Scilab 2026.1.
mode(0)
mprintf("#> %s\n","x=and([1 1;0 1],""c"")")
try
x=and([1 1;0 1],"c")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=tand(45)")
try
x=tand(45)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=sind(30)")
try
x=sind(30)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=cotg(1)")
try
x=cotg(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=sec(0)")
try
x=sec(0)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=acosd(0)")
try
x=acosd(0)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=asinh(1)")
try
x=asinh(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=sinc(0)")
try
x=sinc(0)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=ceil([1.2 -1.2])")
try
x=ceil([1.2 -1.2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=perms([1 2 3])")
try
x=perms([1 2 3])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=cumprod([1 2;3 4],""c"")")
try
x=cumprod([1 2;3 4],"c")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=triu(ones(3,3),1)")
try
x=triu(ones(3,3),1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=toeplitz([1 2 3])")
try
x=toeplitz([1 2 3])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=testmatrix(""magi"",3)")
try
x=testmatrix("magi",3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=companion(poly([1 2],""s""))")
try
x=companion(poly([1 2],"s"))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=ones(3,1)*[1 2]")
try
x=ones(3,1)*[1 2]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=strcat(string([1 2 3]),"" "")")
try
x=strcat(string([1 2 3])," ")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=strsplit(""a1b2"",[""1"" ""2""])")
try
x=strsplit("a1b2",["1" "2"])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[a,b]=strsplit(""a,b;c"",["","";"";""])")
try
[a,b]=strsplit("a,b;c",[",";";"])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=regexp(""a1b22"",""/\d+/"",""o"")")
try
x=regexp("a1b22","/\d+/","o")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[a,b,c,d]=regexp(""k=v"",""/(\w)=(\w)/"")")
try
[a,b,c,d]=regexp("k=v","/(\w)=(\w)/")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=strsubst(""abc"",""/[ab]/"",""x"",""r"")")
try
x=strsubst("abc","/[ab]/","x","r")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=tokenpos(""a b"","" "")")
try
x=tokenpos("a b"," ")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=ascii(""é"")")
try
x=ascii("é")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=length(""é"")")
try
x=length("é")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=convstr([""a"" ""B""],""u"")")
try
x=convstr(["a" "B"],"u")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=strcspn(""abc"",""c"")")
try
x=strcspn("abc","c")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=strspn(""aab"",""a"")")
try
x=strspn("aab","a")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=strchr(""abcabc"",""b"")")
try
x=strchr("abcabc","b")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=isnum(""1.5"")")
try
x=isnum("1.5")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=isascii(""a"")")
try
x=isascii("a")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=string(int32(5))+""x""")
try
x=string(int32(5))+"x"
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=msprintf(""%s"",""a"",""b"")")
try
x=msprintf("%s","a","b")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=isempty(list())")
try
x=isempty(list())
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=isempty({})")
try
x=isempty({})
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=isempty("" "")")
try
x=isempty(" ")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=typeof(fz)")
try
x=typeof(fz)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=typeof(list(1)(1))")
try
x=typeof(list(1)(1))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=sum([%t %t])")
try
x=sum([%t %t])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=find([%f %t])")
try
x=find([%f %t])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=norm([1+%i 2])")
try
x=norm([1+%i 2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=cond([1 2;3 4])")
try
x=cond([1 2;3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=bool2s(%t)+1")
try
x=bool2s(%t)+1
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=zeros(3,3)(2,:)")
try
x=zeros(3,3)(2,:)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=1:3;x(:)=[]")
try
x=1:3;x(:)=[]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=%t;x(3)=%t")
try
x=%t;x(3)=%t
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=int8(5);typeof(x+1)")
try
x=int8(5);typeof(x+1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=floor(int8(5))")
try
x=floor(int8(5))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=double(""a"")")
try
x=double("a")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=asciimat(""ab"")")
try
x=asciimat("ab")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=isreal(%s)")
try
x=isreal(%s)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=members([""a"" ""b""],[""b"" ""c""])")
try
x=members(["a" "b"],["b" "c"])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[u,k]=unique([3 1 3])")
try
[u,k]=unique([3 1 3])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[u,k,n]=unique([""b"" ""a"" ""b""])")
try
[u,k,n]=unique(["b" "a" "b"])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=tabul([1 2 2 5])")
try
x=tabul([1 2 2 5])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=dsearch([1 2 3],[0 1.5 4])")
try
x=dsearch([1 2 3],[0 1.5 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=sum(ones(2,2,2),3)")
try
x=sum(ones(2,2,2),3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=interp1([1 2 3],[4 5 6],[0 1.5],""linear"",""extrap"")")
try
x=interp1([1 2 3],[4 5 6],[0 1.5],"linear","extrap")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=splin([1 2 3],[1 4 9])")
try
x=splin([1 2 3],[1 4 9])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=interp(1.5,[1 2 3],[1 4 9],splin([1 2 3],[1 4 9]))")
try
x=interp(1.5,[1 2 3],[1 4 9],splin([1 2 3],[1 4 9]))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[n,d]=rat(0.75)")
try
[n,d]=rat(0.75)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=primes(1)")
try
x=primes(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=cdfnor(""PQ"",0,0,1)")
try
x=cdfnor("PQ",0,0,1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=erfinv(0.5)")
try
x=erfinv(0.5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=erfc(0.5)")
try
x=erfc(0.5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=gammaln(5)")
try
x=gammaln(5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=clean([1 1e-20])")
try
x=clean([1 1e-20])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=isequal(list(1),list(1))")
try
x=isequal(list(1),list(1))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=assert_checkequal(1,1)")
try
x=assert_checkequal(1,1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","assert_checkequal(1,2)")
try
assert_checkequal(1,2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","assert_checktrue(%f)")
try
assert_checktrue(%f)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","assert_checkalmostequal(1,1+1e-17)")
try
assert_checkalmostequal(1,1+1e-17)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","assert_checkerror(""error(""""a"""")"",""a"")")
try
assert_checkerror("error(""a"")","a")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=exists(""%pi"")")
try
x=exists("%pi")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","%pi=3")
try
%pi=3
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=argn()")
try
x=argn()
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=ones(2,2);x(:,3)=[5;6]")
try
x=ones(2,2);x(:,3)=[5;6]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=sleep(1)")
try
x=sleep(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
