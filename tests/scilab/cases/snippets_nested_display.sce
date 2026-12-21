// Each snippet runs on its own; errors are printed. Expected output: Scilab 2026.1.
mode(0)
mprintf("#> %s\n","l=list(1:8,1:9,1:10,1:11,1:12,1:15)")
try
l=list(1:8,1:9,1:10,1:11,1:12,1:15)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","l=list(100:104,100:110,100:112,1000:1010)")
try
l=list(100:104,100:110,100:112,1000:1010)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","l=list((1:5)/3,(1:4)/3,(1:3)/3,(1:6)/7)")
try
l=list((1:5)/3,(1:4)/3,(1:3)/3,(1:6)/7)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","l=list(""a long string that goes on and on for quite a while to see if it is cut"",""aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"")")
try
l=list("a long string that goes on and on for quite a while to see if it is cut","aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","l=list([""abc"" ""def"" ""ghi"" ""jkl"" ""mno"" ""pqr""],[""abc"" ""def"" ""ghi"" ""jkl""],[""abcdef"" ""defghi"" ""ghijkl""])")
try
l=list(["abc" "def" "ghi" "jkl" "mno" "pqr"],["abc" "def" "ghi" "jkl"],["abcdef" "defghi" "ghijkl"])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","l=list(ones(3,3),ones(4,4),ones(2,5),ones(2,6))")
try
l=list(ones(3,3),ones(4,4),ones(2,5),ones(2,6))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","l=list(1:3>2,(1:20)>2,(1:10)>2,(1:9)>2)")
try
l=list(1:3>2,(1:20)>2,(1:10)>2,(1:9)>2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","l=list(%s+1,%s^2-2*%s,[%s 1],1/%s,1.5*%s,-%s,poly([1 2 3 4 5 6 7 8],""s"",""c""))")
try
l=list(%s+1,%s^2-2*%s,[%s 1],1/%s,1.5*%s,-%s,poly([1 2 3 4 5 6 7 8],"s","c"))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","l=list(1-2*%i,[1+%i 2],-%i,%i,2*%i,1.5+%i*0.5)")
try
l=list(1-2*%i,[1+%i 2],-%i,%i,2*%i,1.5+%i*0.5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","l=list(int8(-3),int32([1 2;3 4]),uint8(1:12))")
try
l=list(int8(-3),int32([1 2;3 4]),uint8(1:12))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","l=list(sparse([1 0;0 1]),{},{1,2;3,4},{1,""a"",[1 2 3],%t,list(1),{2}},cell(3,3))")
try
l=list(sparse([1 0;0 1]),{},{1,2;3,4},{1,"a",[1 2 3],%t,list(1),{2}},cell(3,3))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","l=list(tlist([""t1"",""a""],1),mlist([""m1"",""a""],1),struct(""a"",{1,2}),struct())")
try
l=list(tlist(["t1","a"],1),mlist(["m1","a"],1),struct("a",{1,2}),struct())
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","l=list(1e-20,1/3,1e5,123456.789,-0.1,%nan,%inf,-%inf,[%nan 1],0.1+0.2)")
try
l=list(1e-20,1/3,1e5,123456.789,-0.1,%nan,%inf,-%inf,[%nan 1],0.1+0.2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","l=list(sin,list(list(list(1))))")
try
l=list(sin,list(list(list(1))))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=ffa(x), r=x, endfunction; l=list(ffa)")
try
function r=ffa(x), r=x, endfunction; l=list(ffa)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","c={1.5,-2;""abc"",%t;[1 2;3 4],int8(3)}")
try
c={1.5,-2;"abc",%t;[1 2;3 4],int8(3)}
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","c={1:20,ones(4,4),""a long string that goes on and on for quite a while to see if it is cut""}")
try
c={1:20,ones(4,4),"a long string that goes on and on for quite a while to see if it is cut"}
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","c={sin,%s,1+%i,[],"""" ,{},list(),struct(""a"",1),tlist([""t"",""a""],1),sparse(1),1:3>2}")
try
c={sin,%s,1+%i,[],"" ,{},list(),struct("a",1),tlist(["t","a"],1),sparse(1),1:3>2}
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","c={1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22}")
try
c={1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22}
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","c={""abc"";""d""}")
try
c={"abc";"d"}
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","s=struct(""a"",1:8,""b"",1:12,""c"",ones(3,3),""dd"",1/3,""e"",""str"",""f"",1+%i,""g"",%s)")
try
s=struct("a",1:8,"b",1:12,"c",ones(3,3),"dd",1/3,"e","str","f",1+%i,"g",%s)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","s.x.y.z=1")
try
s.x.y.z=1
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","s=struct(""a"",list(1,""b""),""b"",{{1,2}})")
try
s=struct("a",list(1,"b"),"b",{{1,2}})
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","s=struct(""abc"",tlist([""t1"",""a""],1))")
try
s=struct("abc",tlist(["t1","a"],1))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=[4 5;6 7];x([1 2])")
try
x=[4 5;6 7];x([1 2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x([1;2])")
try
x([1;2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x([1 2;3 4])")
try
x([1 2;3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x([%t %f;%t %t])")
try
x([%t %f;%t %t])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x([%t %f %t])")
try
x([%t %f %t])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=1:4;x([1;2])")
try
x=1:4;x([1;2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x([1 2;3 4])")
try
x([1 2;3 4])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=(1:4)'';x([1 2])")
try
x=(1:4)';x([1 2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=5;x([1 1 1])")
try
x=5;x([1 1 1])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x([1;1])")
try
x([1;1])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=[];x(1:3)=[1 2 3]")
try
x=[];x(1:3)=[1 2 3]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=[];x(1:3)=[1;2;3]")
try
x=[];x(1:3)=[1;2;3]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=[];x(1:3)=5")
try
x=[];x(1:3)=5
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=[];x($+1)=1;x($+1)=2")
try
x=[];x($+1)=1;x($+1)=2
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=[];x(1)=3")
try
x=[];x(1)=3
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=5;x(3)=1")
try
x=5;x(3)=1
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=[1;2];x(4)=9")
try
x=[1;2];x(4)=9
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=[1 2;3 4];x(5)=9")
try
x=[1 2;3 4];x(5)=9
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","x=[1 2;3 4];x(2,:)=[9 8]")
try
x=[1 2;3 4];x(2,:)=[9 8]
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
