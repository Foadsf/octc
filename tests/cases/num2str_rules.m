% column widths, signs, NaN and complex values
1;
function n(varargin), for k=1:numel(varargin), v=varargin{k}; r=num2str(v); for q=1:size(r,1), printf("[%s]\n",r(q,:)); end, end, end
n([1 -300],[-300 1],[-1 -2],[10 -5],[-10 5],[0 0 -3],[-3],[5 NaN],[NaN 5000],[Inf 1],[-Inf 1],[-Inf 10000],[NaN NaN],[NaN;1],[1 2;-3 4],[100000 -1],[99999 1],[1e10 1],[1e15 -1],[1e16 1],[NaN -3],[-3 Inf]);
n([1.5 -2.5],[1.5 NaN],[-Inf 0.5],[100.25 -3],[0.001 1000],[1e-5 1],[1e10 0.5],[1e5+0.5 1],[NaN 0.1;-3 4],[-1.5;2]);
n([1i 2],[1+2i -3-4i],[1.5+2i 3],[complex(1,-0) 2],[1+100i 5],[NaN+1i 2],[Inf-1i 1],[1i;-200],complex(1,NaN),complex(1,-0),-1i,1.5-2.25i,[0.1i 100]);
n(int8([1 -3]),int8([-100 5]),uint8([200 1]),true,[true false],single([1 -3]),single([1.5 -3]),int32([1000 -1;2 3]),zeros(1,0),[],'ab',[1 2 3]==2);

n([1 -2.5],4); n([1 2;3 4],3); n([1+2i 3.5],3); n(int8([1 -2]),3); n([NaN 1.5],3); n([1e16+2 1]); n(1e23); n(-1e16); n([1e10+0.5 1]); n(-0); n([1.5 1e16]); n([0.5;-100.25;NaN]); n(1e16+1i); n(int64([1 9007199254740993]));
function t(varargin), try, disp(mat2str(varargin{:})); catch e, disp(strtok(e.message,"\n")); end, end
 t([1 2],'foo'); t(zeros(0,0,2)); t([1+2i 3]); t([NaN Inf -Inf]); t(-0); t([0.1 1/3],3); t(logical([1 0;0 1]));t(complex(1,-0));t(complex(NaN,NaN)); t(true); t(int8([1 -2;3 4])); t([]);t(pi,[3 4]); t(single(0.1)); t(single(0.1),20); t(1e-20); t(-1.5e300); t(complex(1,-Inf));t(ones(2,2,2));t(complex([1;2],[0;3]),3,'class');t(int64(9007199254740993));t([1 2],'Class');t(zeros(1,0),'class');t(single([]),'class');t(false(0,3),'class');
t([1+2i 3-Inf*i]); t([1+2i;NaN]); t(pi+pi*i,4); t(true,'class'); t(zeros(3,0));
