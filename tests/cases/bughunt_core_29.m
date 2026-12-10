% C29: a class whose property default instantiates itself errors cleanly
% instead of copying a partially-initialised prototype.
addpath(fullfile(fileparts(mfilename('fullpath')), 'bughunt_core'));
ok = false;
try
  r = R29();
catch
  ok = true;
end
assert(ok)
disp('ok bughunt_core_29')
