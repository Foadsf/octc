% classdef with methods in separate files inside an @Class folder
addpath(fullfile(fileparts(mfilename('fullpath')), 'cdef_folder'));
v = Vec2(3, 4);
disp(v.len())
disp(len(v))
w = v.scale(2);
disp(w)
disp(v + w)
u = Vec2.unit();
disp(u)
disp(class(u))
v
disp(ismethod(v, 'scale'))
