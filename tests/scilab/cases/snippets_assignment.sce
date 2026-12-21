// Each snippet runs on its own; errors are printed. Expected output: Scilab 2026.1.
mode(0)
mprintf("#> %s\n","x(:,2)=[7;6]")
try
x(:,2)=[7;6]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x(:,2)=[7 6]")
try
x(:,2)=[7 6]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x(1,:)=5")
try
x(1,:)=5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=1:3;x(2)=int8(5)")
try
x=1:3;x(2)=int8(5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=int8(1:3);x(2)=2.7")
try
x=int8(1:3);x(2)=2.7
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=[%t %f];x(1)=5")
try
x=[%t %f];x(1)=5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=1:3;x(2)=%t")
try
x=1:3;x(2)=%t
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=1:3;x(2)=%i")
try
x=1:3;x(2)=%i
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=1:3;x(2)=%s")
try
x=1:3;x(2)=%s
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=zeros(2,2);x(:)=1:4")
try
x=zeros(2,2);x(:)=1:4
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=1:5;x(x>2)=0")
try
x=1:5;x(x>2)=0
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=1:5;x(x>2)=[]")
try
x=1:5;x(x>2)=[]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=1:5;x([])")
try
x=1:5;x([])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=1:5;x([])=[]")
try
x=1:5;x([])=[]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=1:5;x([])=3")
try
x=1:5;x([])=3
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=hypermat")
try
x=hypermat
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=zeros(2,2,2);x(:,:,1)=1")
try
x=zeros(2,2,2);x(:,:,1)=1
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x(:,:,2)")
try
x(:,:,2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","size(x)")
try
size(x)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=zeros(2,3);x(:,:,2)=ones(2,3)")
try
x=zeros(2,3);x(:,:,2)=ones(2,3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","sum(x)")
try
sum(x)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","p=poly([1.5 -2.25 1/3],""s"",""c"")")
try
p=poly([1.5 -2.25 1/3],"s","c")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","p=poly(1:12,""s"",""c"")")
try
p=poly(1:12,"s","c")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","p=poly((1:12)*1000,""s"",""c"")")
try
p=poly((1:12)*1000,"s","c")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","p=[poly(1:12,""s"",""c"");%s]")
try
p=[poly(1:12,"s","c");%s]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","p=[1+%s 2;%s 3+%s]*1.5")
try
p=[1+%s 2;%s 3+%s]*1.5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","p=%s^10")
try
p=%s^10
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","p=1e-3*%s")
try
p=1e-3*%s
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","p=1e-12*%s+1")
try
p=1e-12*%s+1
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","p=(1+2*%i)*%s+3")
try
p=(1+2*%i)*%s+3
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","r=[%s/(%s+1);1/(%s^2+1.5)]")
try
r=[%s/(%s+1);1/(%s^2+1.5)]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","r=[%s/(%s+1) 1/(%s^2+1.5);1/%s 2/%s]")
try
r=[%s/(%s+1) 1/(%s^2+1.5);1/%s 2/%s]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","r=%s/2")
try
r=%s/2
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","r=1/(2*%s)")
try
r=1/(2*%s)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","r=(2*%s+2)/(4*%s+4)")
try
r=(2*%s+2)/(4*%s+4)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","r=(1+%s)/3")
try
r=(1+%s)/3
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","r=1/(%s*(%s+1)*(%s+2))")
try
r=1/(%s*(%s+1)*(%s+2))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","r=%s+1/%s")
try
r=%s+1/%s
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","r=[1/%s 2]")
try
r=[1/%s 2]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","r=2*(1/%s)")
try
r=2*(1/%s)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","r=(1/%s)/(1/%s^2)")
try
r=(1/%s)/(1/%s^2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","r=1/%s-1/%s")
try
r=1/%s-1/%s
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","r=poly(1:12,""s"",""c"")/%s")
try
r=poly(1:12,"s","c")/%s
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","%s+%z")
try
%s+%z
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string([%s 1/3*%s+2])")
try
string([%s 1/3*%s+2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string(1/3+%i/7)")
try
string(1/3+%i/7)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string(list(1,2))")
try
string(list(1,2))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string([1.5+%i 2])")
try
string([1.5+%i 2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string(sin)")
try
string(sin)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string(ffa)")
try
string(ffa)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string([1 1e10 0.1])")
try
string([1 1e10 0.1])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string(-1e-5)")
try
string(-1e-5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string(1e-7)")
try
string(1e-7)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string(1.123456789e8)")
try
string(1.123456789e8)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string(12345678.9)")
try
string(12345678.9)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string(%nan)")
try
string(%nan)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string(-%inf)")
try
string(-%inf)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string([%t %f])")
try
string([%t %f])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string(int8([1 -2]))")
try
string(int8([1 -2]))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string(100000000)")
try
string(100000000)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","string(1e5/3)")
try
string(1e5/3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","sci2exp(1/3)")
try
sci2exp(1/3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","sci2exp([1;2])")
try
sci2exp([1;2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","sci2exp(%t)")
try
sci2exp(%t)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","sci2exp(%s+1)")
try
sci2exp(%s+1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","sci2exp(1+2*%i)")
try
sci2exp(1+2*%i)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","sci2exp(int8(1))")
try
sci2exp(int8(1))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","sci2exp(list(1,""a""))")
try
sci2exp(list(1,"a"))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","sci2exp(struct(""a"",1))")
try
sci2exp(struct("a",1))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","sci2exp(1e-10)")
try
sci2exp(1e-10)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","sci2exp([])")
try
sci2exp([])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","sci2exp([""a"" ""b""],""x"")")
try
sci2exp(["a" "b"],"x")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","sci2exp(1:3)")
try
sci2exp(1:3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","sci2exp(0.1+0.2)")
try
sci2exp(0.1+0.2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
