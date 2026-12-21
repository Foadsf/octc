// Each snippet runs on its own; errors are printed. Expected output: Scilab 2026.1.
mode(0)
mprintf("#> %s\n","%i*%i")
try
%i*%i
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","%i^2")
try
%i^2
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","(1+%i)*(1-%i)")
try
(1+%i)*(1-%i)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","%i-%i")
try
%i-%i
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","exp(%i*%pi)")
try
exp(%i*%pi)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","abs(%i)")
try
abs(%i)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","0*%i")
try
0*%i
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=[1+%i 2];x(2)")
try
x=[1+%i 2];x(2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x(1)")
try
x(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","real(x)")
try
real(x)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","sqrt([4 9])")
try
sqrt([4 9])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","sqrt([-4 9])")
try
sqrt([-4 9])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","sum([1+%i 1-%i])")
try
sum([1+%i 1-%i])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","conj(2)")
try
conj(2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","(-8)^(1/3)")
try
(-8)^(1/3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[-1 4].^0.5")
try
[-1 4].^0.5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","(-1)^0.5")
try
(-1)^0.5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","(-2)^2")
try
(-2)^2
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","roots([1 -3 2])")
try
roots([1 -3 2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","spec([2 0;0 3])")
try
spec([2 0;0 3])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","spec([0 1;-1 0])")
try
spec([0 1;-1 0])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[v,d]=spec([2 0;0 3])")
try
[v,d]=spec([2 0;0 3])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[q,r]=qr([1 2;3 4]);r")
try
[q,r]=qr([1 2;3 4]);r
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[l,u]=lu([1 2;3 4])")
try
[l,u]=lu([1 2;3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[l,u,p]=lu([1 2;3 4])")
try
[l,u,p]=lu([1 2;3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[u,s,v]=svd([3 0;0 4]);s")
try
[u,s,v]=svd([3 0;0 4]);s
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","svd([3 0;0 4])")
try
svd([3 0;0 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","chol([4 2;2 3])")
try
chol([4 2;2 3])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","expm([0 1;0 0])")
try
expm([0 1;0 0])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","logm([1 0;0 1])")
try
logm([1 0;0 1])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","sqrtm([4 0;0 9])")
try
sqrtm([4 0;0 9])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","orth([1 0;0 1])")
try
orth([1 0;0 1])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","pinv([1 2;3 4])")
try
pinv([1 2;3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[1 2;3 4]\[5;6]")
try
[1 2;3 4]\[5;6]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[1 2;3 4]/[5 6;7 8]")
try
[1 2;3 4]/[5 6;7 8]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","1/[1 2]")
try
1/[1 2]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function yd=fo(t,y), yd=-y, endfunction")
try
function yd=fo(t,y), yd=-y, endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function y=fz(x), y=x^2-2, endfunction")
try
function y=fz(x), y=x^2-2, endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=fsolve(1,fz)")
try
x=fsolve(1,fz)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function [f,g,ind]=co(x,ind), f=(x-3)^2; g=2*(x-3); endfunction")
try
function [f,g,ind]=co(x,ind), f=(x-3)^2; g=2*(x-3); endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[f,x]=optim(co,0)")
try
[f,x]=optim(co,0)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=fminsearch(fz,1);abs(x)<1e-3")
try
x=fminsearch(fz,1);abs(x)<1e-3
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[x,f]=lsqrsolve([0;0],deff(""y=ff(x,m)"",""y=[x(1)-1;x(2)-2]""),2)")
try
[x,f]=lsqrsolve([0;0],deff("y=ff(x,m)","y=[x(1)-1;x(2)-2]"),2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=getdate();size(x)")
try
x=getdate();size(x)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","mdelete(""zz_t.txt"");isfile(""zz_t.txt"")")
try
mdelete("zz_t.txt");isfile("zz_t.txt")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","strsubst(fileparts(""/a/b/c.txt""),""\"",""/"")")
try
strsubst(fileparts("/a/b/c.txt"),"\","/")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[p,f,e]=fileparts(""/a/b/c.txt"");p=strsubst(p,""\"",""/""),f,e")
try
[p,f,e]=fileparts("/a/b/c.txt");p=strsubst(p,"\","/"),f,e
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","strsubst(fullfile(""a"",""b""),""\"",""/"")")
try
strsubst(fullfile("a","b"),"\","/")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","basename(""a/b.c"")")
try
basename("a/b.c")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=fieldnames(struct(""a"",1,""b"",2))")
try
x=fieldnames(struct("a",1,"b",2))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=getfield(1,list(4,5))")
try
x=getfield(1,list(4,5))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=getfield(""a"",struct(""a"",7))")
try
x=getfield("a",struct("a",7))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=list2vec(list(1,2))")
try
x=list2vec(list(1,2))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=cellfun(""isempty"",{1,[]})")
try
x=cellfun("isempty",{1,[]})
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=iconvert(5,1)")
try
x=iconvert(5,1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=sum(1:10)")
try
x=sum(1:10)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=%eps")
try
x=%eps
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=nearfloat(""succ"",1)")
try
x=nearfloat("succ",1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=cumsum(1:4)")
try
x=cumsum(1:4)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=mean([1 2;3 4],""c"")")
try
x=mean([1 2;3 4],"c")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=max(1,2,3)")
try
x=max(1,2,3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=max(list(1,5))")
try
x=max(list(1,5))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
