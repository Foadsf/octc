// control flow
mode(0)
for i = 1:3, disp(i), end
for x = [1 2; 3 4], x, end
for s = ["a" "b"], mprintf("%s\n", s); end
for e = list(1, "z", [1 2]), disp(e); end
k = 0;
while k < 3 do k = k + 1; end
k
while %t
    k = k - 1;
    if k == 1 then continue; end
    if k < 0 then break; end
    mprintf("k=%d\n", k);
end
for i = 1:2
    for j = 1:3
        if j == 2 then break; end
        mprintf("%d %d\n", i, j);
    end
end
select 3
case 1 then disp("one")
case {2, 3} then disp("two or three")
else disp("other")
end
select "abc"
case "x" then
    disp("x");
case "abc" then
    disp("found");
end
n = 5;
if n < 3 then
    disp("small");
elseif n < 10
    disp("medium");
else
    disp("large");
end
if [1 1 1] then disp("all nonzero"), end
if [1 0 1] then disp("yes"), else disp("no"), end
if [] then disp("yes"), else disp("empty is false"), end
if %t & ~%f | %f then disp("ok"), end
a = 3; b = 4;
if a > 2 && b > 5 then disp("both"), elseif a > 2 || b > 5 then disp("one"), end
for i = 5:-2:1, mprintf("%d ", i); end
mprintf("\n");
for t = 0:0.25:1, mprintf("%g ", t); end
mprintf("\n");
for i = [], disp("never"); end
try
    x = [1 2 3](5);
catch
    disp(lasterror());
end
try
    error("custom message");
catch
    [msg, num] = lasterror()
end
try
    y = undefined_thing + 1;
catch
    mprintf("caught: %s\n", lasterror());
end
try
    [1 2 3] * [4 5 6];
catch
    mprintf("caught: %s\n", lasterror());
end
try
    [1 2] + [1 2 3];
catch
    mprintf("caught: %s\n", lasterror());
end
try
    [1 2; 3];
catch
    mprintf("caught: %s\n", lasterror());
end
