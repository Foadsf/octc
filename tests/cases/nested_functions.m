% nested functions: shared variables, handles, own locals
% (Octave only supports nested functions in function files: see lib_nest_*.m)
disp(lib_nest_counter_demo(10))
disp(lib_nest_has_files('d', 2))
disp(lib_nest_has_files('d', 5))
h = lib_nest_make_acc();
h{1}(7);
disp(h{2}())
disp(lib_nest_apply_nested([1 2 3]))
disp(lib_nest_outer_levels(1))
disp(lib_nest_recurse(4))
[s, t] = lib_nest_two_out(10)
