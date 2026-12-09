% classdef odds and ends: implicit constructors, super calls, nested property assignment, multiple outputs
addpath(fullfile(fileparts(mfilename('fullpath')), 'cdef_misc'));
b = Base3(1, 2, 3);        % implicit arguments to a constructor that takes varargin
disp(b.tag)
t = Top3();
disp(t.log)
disp(t.who())
disp(who(t))
disp(t.tag)
disp(t.level)
[p, q] = t.pair();
printf('%d %s\n', p, q);
[x, y, z] = t.spread(3);
disp([x y z])
t2 = t.push('alpha').push('beta');
disp(t2.count())
disp(t.count())
disp(t2.data.v)
disp(t2.names)
t2 = t2.setgrid(2, [4 5 6]);
disp(t2.grid)
t2.data.a.b = 99;
disp(t2.data.a.b)
disp(t.data.a.b)
t2.data.a.c.d = 'deep';
disp(t2.data.a.c.d)
disp(t2.names{end})
disp(numel(t2.names{1}))
disp(t2.twice(21))
disp(t2.data.v(end))
disp(t2.grid(2, end))
u = Top3.make();
disp(class(u))
disp(isa(u, 'Base3'))
disp(isa(u, 'Mid3'))
w = u.twice(4);
disp(w)
st = struct('obj', u);
disp(st.obj.level)
st.obj.level = 8;
disp(st.obj.level)
disp(u.level)
c = {u, t2};
c{2}.level = 3;
disp(c{2}.level)
disp(t2.level)
m = [1 2 3](2);
disp(m)
disp(isempty(b.log))
disp(numel(b.log))
k = cellfun(@(o) o.level, {u, t, t2});
disp(k)
