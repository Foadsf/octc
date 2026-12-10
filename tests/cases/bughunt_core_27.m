% C27: indexing an object with a cell subscript errors cleanly.
addpath(fullfile(fileparts(mfilename('fullpath')), 'bughunt_core'));
v = V3(3);
ok = false;
try
  w = v({1});
catch
  ok = true;
end
assert(ok)
assert(v(1).x == 3)
disp('ok bughunt_core_27')
