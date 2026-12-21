// Each snippet runs on its own; errors are printed. Expected output: Scilab 2026.1.
mode(0)
mprintf("#> %s\n","x=sum([1 2;3 4],""r"")")
try
x=sum([1 2;3 4],"r")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=sum([1 2;3 4],1)")
try
x=sum([1 2;3 4],1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=sum([1 2;3 4],""c"")")
try
x=sum([1 2;3 4],"c")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=prod([1 2;3 4])")
try
x=prod([1 2;3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=cumsum([1 2;3 4])")
try
x=cumsum([1 2;3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=cumsum([1 2;3 4],""r"")")
try
x=cumsum([1 2;3 4],"r")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=cumprod([1 2 3])")
try
x=cumprod([1 2 3])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=mean([1 2;3 4])")
try
x=mean([1 2;3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=mean([1 2;3 4],""r"")")
try
x=mean([1 2;3 4],"r")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=median([1 3 2 9])")
try
x=median([1 3 2 9])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=stdev([1 2 3 4])")
try
x=stdev([1 2 3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=variance([1 2 3 4])")
try
x=variance([1 2 3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=sort([3 1 2])")
try
x=sort([3 1 2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[s,k]=gsort([3 1 2])")
try
[s,k]=gsort([3 1 2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=gsort([3 1 2],""g"",""i"")")
try
x=gsort([3 1 2],"g","i")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=gsort([3 1;2 5],""r"",""i"")")
try
x=gsort([3 1;2 5],"r","i")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=gsort([""b"" ""a"" ""c""])")
try
x=gsort(["b" "a" "c"])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=gsort([1 2;1 1;0 5],""lr"",""i"")")
try
x=gsort([1 2;1 1;0 5],"lr","i")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=gsort([1 2;1 1;0 5],""lr"",""d"")")
try
x=gsort([1 2;1 1;0 5],"lr","d")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=find([0 1 1])")
try
x=find([0 1 1])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=find([0 1;1 1])")
try
x=find([0 1;1 1])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[i,j]=find([0 1;1 1])")
try
[i,j]=find([0 1;1 1])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=find([0 0])")
try
x=find([0 0])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=find([1 1 1],2)")
try
x=find([1 1 1],2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=unique([3 1 1 2])")
try
x=unique([3 1 1 2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=unique([""b"" ""a"" ""b""])")
try
x=unique(["b" "a" "b"])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=unique([3;1;1])")
try
x=unique([3;1;1])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=union([1 2],[2 3])")
try
x=union([1 2],[2 3])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=intersect([1 2 3],[2 3 4])")
try
x=intersect([1 2 3],[2 3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[x,ka,kb]=intersect([1 2 3],[2 3 4])")
try
[x,ka,kb]=intersect([1 2 3],[2 3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=setdiff([1 2 3],2)")
try
x=setdiff([1 2 3],2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=members([1 5],[1 2 3])")
try
x=members([1 5],[1 2 3])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=vectorfind([1 2;3 4],[3 4],""r"")")
try
x=vectorfind([1 2;3 4],[3 4],"r")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=and([%t %f])")
try
x=and([%t %f])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=or([%t %f])")
try
x=or([%t %f])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=and([%t %f;%t %t],""r"")")
try
x=and([%t %f;%t %t],"r")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=bool2s([%t %f])")
try
x=bool2s([%t %f])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=linspace(0,1,5)")
try
x=linspace(0,1,5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=logspace(0,2,3)")
try
x=logspace(0,2,3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=ones(2,2)")
try
x=ones(2,2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=ones([1 2;3 4])")
try
x=ones([1 2;3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=zeros([1 2 3])")
try
x=zeros([1 2 3])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=eye(2,3)")
try
x=eye(2,3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=eye(3)")
try
x=eye(3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=diag([1 2])")
try
x=diag([1 2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=diag([1 2;3 4])")
try
x=diag([1 2;3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=diag([1 2],1)")
try
x=diag([1 2],1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=triu([1 2;3 4])")
try
x=triu([1 2;3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=tril([1 2;3 4])")
try
x=tril([1 2;3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=grand(1,3,""unf"",0,1)")
try
x=grand(1,3,"unf",0,1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","grand(""setsd"",1); x=grand(1,3,""def"")")
try
grand("setsd",1); x=grand(1,3,"def")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=grand(1,3,""uin"",1,10)")
try
x=grand(1,3,"uin",1,10)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=repmat([1 2],2,2)")
try
x=repmat([1 2],2,2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=matrix(1:6,2,3)")
try
x=matrix(1:6,2,3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=matrix(1:6,2,-1)")
try
x=matrix(1:6,2,-1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=matrix(1:6,[3 2])")
try
x=matrix(1:6,[3 2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=flipdim([1 2 3],2)")
try
x=flipdim([1 2 3],2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=permute([1 2;3 4],[2 1])")
try
x=permute([1 2;3 4],[2 1])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=cat(1,[1 2],[3 4])")
try
x=cat(1,[1 2],[3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=[1 2]''")
try
x=[1 2]'
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=[1+%i 2]''")
try
x=[1+%i 2]'
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=[1+%i 2].''")
try
x=[1+%i 2].'
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=kron([1 2],[1 1])")
try
x=kron([1 2],[1 1])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=circshift([1 2 3 4],1)")
try
x=circshift([1 2 3 4],1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=diff([1 4 9])")
try
x=diff([1 4 9])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=numel([1 2 3])")
try
x=numel([1 2 3])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=ndims(ones(2,3))")
try
x=ndims(ones(2,3))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=size(1,1)")
try
x=size(1,1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=modulo(-7,3)")
try
x=modulo(-7,3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=pmodulo(-7,3)")
try
x=pmodulo(-7,3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=modulo(5.5,2)")
try
x=modulo(5.5,2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=round(2.5)")
try
x=round(2.5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=round(-2.5)")
try
x=round(-2.5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=fix(-2.5)")
try
x=fix(-2.5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=int(2.7)")
try
x=int(2.7)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=floor(-2.5)")
try
x=floor(-2.5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=ceil(2.1)")
try
x=ceil(2.1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=abs(-3)")
try
x=abs(-3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=sign(-3)")
try
x=sign(-3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=sqrt(-1)")
try
x=sqrt(-1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=sqrt(4)")
try
x=sqrt(4)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=log(-1)")
try
x=log(-1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=exp(1)")
try
x=exp(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=log10(1000)")
try
x=log10(1000)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=log2(8)")
try
x=log2(8)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=log1p(0)")
try
x=log1p(0)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=expm1(0)")
try
x=expm1(0)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=atan(1,1)")
try
x=atan(1,1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=atan(1)")
try
x=atan(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=asin(2)")
try
x=asin(2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=sinh(1)")
try
x=sinh(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=gamma(5)")
try
x=gamma(5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=factorial(5)")
try
x=factorial(5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=nchoosek(5,2)")
try
x=nchoosek(5,2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=erf(0.5)")
try
x=erf(0.5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=beta(2,3)")
try
x=beta(2,3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=gcd([12 18])")
try
x=gcd([12 18])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=lcm([4 6])")
try
x=lcm([4 6])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=primes(20)")
try
x=primes(20)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
