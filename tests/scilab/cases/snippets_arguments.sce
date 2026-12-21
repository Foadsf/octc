// Each snippet runs on its own; errors are printed. Expected output: Scilab 2026.1.
mode(0)
mprintf("#> %s\n","function r=b1(x) | arguments | x {mustBeNonpositive} | end | r=1; | endfunction")
try
function r=b1(x)
arguments
x {mustBeNonpositive}
end
r=1;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b1(-1);")
try
b1(-1);
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b1(1)")
try
b1(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=b2(x) | arguments | x {mustBeNonnegative} | end | r=1; | endfunction")
try
function r=b2(x)
arguments
x {mustBeNonnegative}
end
r=1;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b2(1);")
try
b2(1);
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b2(-1)")
try
b2(-1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=b3(x) | arguments | x {mustBeNegative} | end | r=1; | endfunction")
try
function r=b3(x)
arguments
x {mustBeNegative}
end
r=1;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b3(-1);")
try
b3(-1);
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b3(1)")
try
b3(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=b4(x) | arguments | x {mustBeReal} | end | r=1; | endfunction")
try
function r=b4(x)
arguments
x {mustBeReal}
end
r=1;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b4(1);")
try
b4(1);
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b4(%i)")
try
b4(%i)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=b5(x) | arguments | x {mustBeNumeric} | end | r=1; | endfunction")
try
function r=b5(x)
arguments
x {mustBeNumeric}
end
r=1;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b5(1);")
try
b5(1);
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b5(""a"")")
try
b5("a")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=b6(x) | arguments | x {mustBeNumericOrBoolean} | end | r=1; | endfunction")
try
function r=b6(x)
arguments
x {mustBeNumericOrBoolean}
end
r=1;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b6(%t);")
try
b6(%t);
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b6(""a"")")
try
b6("a")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=b7(x) | arguments | x {mustBeFinite} | end | r=1; | endfunction")
try
function r=b7(x)
arguments
x {mustBeFinite}
end
r=1;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b7(1);")
try
b7(1);
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b7(%inf)")
try
b7(%inf)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=b8(x) | arguments | x {mustBeNonzero} | end | r=1; | endfunction")
try
function r=b8(x)
arguments
x {mustBeNonzero}
end
r=1;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b8(1);")
try
b8(1);
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b8(0)")
try
b8(0)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=b9(x) | arguments | x {mustBeScalar} | end | r=1; | endfunction")
try
function r=b9(x)
arguments
x {mustBeScalar}
end
r=1;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b9(1);")
try
b9(1);
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b9([1,2])")
try
b9([1,2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=b10(x) | arguments | x {mustBeScalarOrEmpty} | end | r=1; | endfunction")
try
function r=b10(x)
arguments
x {mustBeScalarOrEmpty}
end
r=1;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b10([]);")
try
b10([]);
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b10([1,2])")
try
b10([1,2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=b11(x) | arguments | x {mustBeVector} | end | r=1; | endfunction")
try
function r=b11(x)
arguments
x {mustBeVector}
end
r=1;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b11([1,2]);")
try
b11([1,2]);
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b11(eye(2,2))")
try
b11(eye(2,2))
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=b12(x) | arguments | x {mustBeRow} | end | r=1; | endfunction")
try
function r=b12(x)
arguments
x {mustBeRow}
end
r=1;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b12([1,2]);")
try
b12([1,2]);
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b12([1;2])")
try
b12([1;2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=b13(x) | arguments | x {mustBeColumn} | end | r=1; | endfunction")
try
function r=b13(x)
arguments
x {mustBeColumn}
end
r=1;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b13([1;2]);")
try
b13([1;2]);
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b13([1,2])")
try
b13([1,2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=b14(x) | arguments | x {mustBeSquare} | end | r=1; | endfunction")
try
function r=b14(x)
arguments
x {mustBeSquare}
end
r=1;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b14(eye(2,2));")
try
b14(eye(2,2));
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b14([1,2])")
try
b14([1,2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=b15(x) | arguments | x {mustBeNonNan} | end | r=1; | endfunction")
try
function r=b15(x)
arguments
x {mustBeNonNan}
end
r=1;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b15(1);")
try
b15(1);
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b15(%nan)")
try
b15(%nan)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=b20(x) | arguments | x {mustBeFile} | end | r=1; | endfunction")
try
function r=b20(x)
arguments
x {mustBeFile}
end
r=1;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b20(""x"");")
try
b20("x");
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b20(""nofile"")")
try
b20("nofile")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=b23(x) | arguments | x {mustBeGreaterThan(x,2)} | end | r=1; | endfunction")
try
function r=b23(x)
arguments
x {mustBeGreaterThan(x,2)}
end
r=1;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b23(3);")
try
b23(3);
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b23(1)")
try
b23(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=b24(x) | arguments | x {mustBeGreaterThanOrEqual(x,2)} | end | r=1; | endfunction")
try
function r=b24(x)
arguments
x {mustBeGreaterThanOrEqual(x,2)}
end
r=1;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b24(2);")
try
b24(2);
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b24(1)")
try
b24(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=b25(x) | arguments | x {mustBeLessThan(x,2)} | end | r=1; | endfunction")
try
function r=b25(x)
arguments
x {mustBeLessThan(x,2)}
end
r=1;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b25(1);")
try
b25(1);
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b25(3)")
try
b25(3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=b26(x) | arguments | x {mustBeLessThanOrEqual(x,2)} | end | r=1; | endfunction")
try
function r=b26(x)
arguments
x {mustBeLessThanOrEqual(x,2)}
end
r=1;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b26(2);")
try
b26(2);
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b26(3)")
try
b26(3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=b27(x) | arguments | x {mustBeInRange(x,1,3)} | end | r=1; | endfunction")
try
function r=b27(x)
arguments
x {mustBeInRange(x,1,3)}
end
r=1;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b27(2);")
try
b27(2);
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b27(5)")
try
b27(5)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=b28(x) | arguments | x {mustBeA(x,""string"")} | end | r=1; | endfunction")
try
function r=b28(x)
arguments
x {mustBeA(x,"string")}
end
r=1;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b28(""a"");")
try
b28("a");
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b28(1)")
try
b28(1)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=b29(x) | arguments | x {mustBeMember(x,[1,2])} | end | r=1; | endfunction")
try
function r=b29(x)
arguments
x {mustBeMember(x,[1,2])}
end
r=1;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b29(1);")
try
b29(1);
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b29(3)")
try
b29(3)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=b30(x) | arguments | x {mustBeSameType(x,1)} | end | r=1; | endfunction")
try
function r=b30(x)
arguments
x {mustBeSameType(x,1)}
end
r=1;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b30(1);")
try
b30(1);
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b30(""a"")")
try
b30("a")
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=b31(x) | arguments | x {mustBeEqualDims(x,1)} | end | r=1; | endfunction")
try
function r=b31(x)
arguments
x {mustBeEqualDims(x,1)}
end
r=1;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b31(1);")
try
b31(1);
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","b31([1,2])")
try
b31([1,2])
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","function r=c1(x) | arguments | x | end | r=1; | endfunction")
try
function r=c1(x)
arguments
x
end
r=1;
endfunction
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","c1()")
try
c1()
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
mprintf("#> %s\n","c1(1,2)")
try
c1(1,2)
catch
mprintf("!! %s\n",strcat(lasterror()," // "))
end
