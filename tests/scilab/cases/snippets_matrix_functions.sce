// Each snippet runs on its own; errors are printed. Expected output: Scilab 2026.1.
mode(0)
mprintf("#> %s\n","x=factor(12)")
try
x=factor(12)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=nthroot(27,3)")
try
x=nthroot(27,3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=norm([3 4])")
try
x=norm([3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=norm([1 2;3 4])")
try
x=norm([1 2;3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=norm([1 2;3 4],""fro"")")
try
x=norm([1 2;3 4],"fro")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=norm([1 2;3 4],1)")
try
x=norm([1 2;3 4],1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=norm([1 2 3],%inf)")
try
x=norm([1 2 3],%inf)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=cross([1 0 0],[0 1 0])")
try
x=cross([1 0 0],[0 1 0])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=trace([1 2;3 4])")
try
x=trace([1 2;3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=rank([1 2;2 4])")
try
x=rank([1 2;2 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=det([1 2;3 4])")
try
x=det([1 2;3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=inv([2 0;0 4])")
try
x=inv([2 0;0 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=real(1+2*%i)")
try
x=real(1+2*%i)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=imag(1+2*%i)")
try
x=imag(1+2*%i)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=conj(1+2*%i)")
try
x=conj(1+2*%i)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=abs(3+4*%i)")
try
x=abs(3+4*%i)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[r,t]=polar(1)")
try
[r,t]=polar(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=isreal(1+0*%i)")
try
x=isreal(1+0*%i)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=isreal(1)")
try
x=isreal(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=nnz([1 0 2])")
try
x=nnz([1 0 2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=histc([1 2 2 3],[0 1 2 3])")
try
x=histc([1 2 2 3],[0 1 2 3])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=interp1([1 2 3],[4 5 6],2.5)")
try
x=interp1([1 2 3],[4 5 6],2.5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=interpln([1 2 3;4 5 6],2.5)")
try
x=interpln([1 2 3;4 5 6],2.5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=intsplin([0 1 2],[0 1 4])")
try
x=intsplin([0 1 2],[0 1 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=inttrap([0 1 2],[0 1 4])")
try
x=inttrap([0 1 2],[0 1 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=integrate(""x^2"",""x"",0,1)")
try
x=integrate("x^2","x",0,1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=intg(0,1,sin)")
try
x=intg(0,1,sin)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=polyval([1 2],3)")
try
x=polyval([1 2],3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=bitand(5,3)")
try
x=bitand(5,3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=bitor(5,3)")
try
x=bitor(5,3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=bitxor(5,3)")
try
x=bitxor(5,3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=bitset(5,2)")
try
x=bitset(5,2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=isnan([1 %nan])")
try
x=isnan([1 %nan])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=isinf([1 %inf])")
try
x=isinf([1 %inf])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=isequal([1 2],[1 2])")
try
x=isequal([1 2],[1 2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=isequal(1,""a"")")
try
x=isequal(1,"a")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=type(1)")
try
x=type(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=type(""a"")")
try
x=type("a")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=type(list())")
try
x=type(list())
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=type(sin)")
try
x=type(sin)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=type(%t)")
try
x=type(%t)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=type(int8(1))")
try
x=type(int8(1))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=type(struct())")
try
x=type(struct())
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=type({})")
try
x=type({})
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=typeof(struct())")
try
x=typeof(struct())
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=typeof({})")
try
x=typeof({})
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=typeof(list())")
try
x=typeof(list())
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=typeof(1/%s)")
try
x=typeof(1/%s)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=typeof(int8(1))")
try
x=typeof(int8(1))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=typeof(sparse(1))")
try
x=typeof(sparse(1))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=typeof(tlist([""foo"",""a""],1))")
try
x=typeof(tlist(["foo","a"],1))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=typeof(""a"")")
try
x=typeof("a")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=typeof(%t)")
try
x=typeof(%t)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=inttype(int8(1))")
try
x=inttype(int8(1))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=isscalar(1)")
try
x=isscalar(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=isvector([1 2])")
try
x=isvector([1 2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=issquare(ones(2,2))")
try
x=issquare(ones(2,2))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=isrow([1 2])")
try
x=isrow([1 2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=iscolumn([1 2])")
try
x=iscolumn([1 2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=ismatrix(1)")
try
x=ismatrix(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=iscell({1})")
try
x=iscell({1})
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=iscellstr({""a""})")
try
x=iscellstr({"a"})
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=isstruct(struct())")
try
x=isstruct(struct())
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=isdef(""x"")")
try
x=isdef("x")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=isdef(""nope"")")
try
x=isdef("nope")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=exists(""x"")")
try
x=exists("x")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=exists(""sin"")")
try
x=exists("sin")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=isfield(struct(""a"",1),[""a"" ""b""])")
try
x=isfield(struct("a",1),["a" "b"])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=definedfields(list(1,,3))")
try
x=definedfields(list(1,,3))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=cell2mat({1,2;3,4})")
try
x=cell2mat({1,2;3,4})
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=num2cell([1 2])")
try
x=num2cell([1 2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=makecell([1 2],1,2)")
try
x=makecell([1 2],1,2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=weekday(730486)")
try
x=weekday(730486)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=null()")
try
x=null()
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=isglobal(""x"")")
try
x=isglobal("x")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=meshgrid(1:2,1:3)")
try
x=meshgrid(1:2,1:3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","[X,Y]=meshgrid(1:2,1:3)")
try
[X,Y]=meshgrid(1:2,1:3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=ndgrid(1:2,1:2)")
try
x=ndgrid(1:2,1:2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=cumsum([%t %t])")
try
x=cumsum([%t %t])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=sum([])")
try
x=sum([])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=max([])")
try
x=max([])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=prod([])")
try
x=prod([])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=mean([])")
try
x=mean([])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=sum(int8([100 100]))")
try
x=sum(int8([100 100]))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=resize_matrix([1 2;3 4],3,3)")
try
x=resize_matrix([1 2;3 4],3,3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=bitcmp(5,8)")
try
x=bitcmp(5,8)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=evstr([""1"" ""2+1""])")
try
x=evstr(["1" "2+1"])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=execstr(""error(""""a"""")"",""errcatch"")")
try
x=execstr("error(""a"")","errcatch")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=lasterror()")
try
x=lasterror()
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=execstr(""y=1"",""errcatch"")")
try
x=execstr("y=1","errcatch")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","warning(""careful"")")
try
warning("careful")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=squeeze(ones(1,1,3))")
try
x=squeeze(ones(1,1,3))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=nanmax([1 %nan 3])")
try
x=nanmax([1 %nan 3])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=fft([1 2 3 4])")
try
x=fft([1 2 3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=ifft([1 2 3 4])")
try
x=ifft([1 2 3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=fft([1 2 3 4],-1)")
try
x=fft([1 2 3 4],-1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=conv([1 2],[1 3])")
try
x=conv([1 2],[1 3])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=convol([1 2],[1 3])")
try
x=convol([1 2],[1 3])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=filter(1,[1 -0.5],[1 1 1])")
try
x=filter(1,[1 -0.5],[1 1 1])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
