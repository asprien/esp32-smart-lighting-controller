function build_model()
% Build a hardware-independent, three-channel discrete Simulink model.
p = model_parameters();
name = 'three_zone_lighting';
root = fileparts(mfilename('fullpath'));
file = fullfile(root, [name '.slx']);
if bdIsLoaded(name), close_system(name,0); end
new_system(name);
set_param(name,'Solver','FixedStepDiscrete','FixedStep',num2str(p.sampleTime), ...
    'StopTime','4','SaveTime','on','TimeSaveName','tout');
for k = 1:3
    sub = sprintf('%s/Channel_%d',name,k);
    add_block('simulink/Ports & Subsystems/Subsystem',sub, ...
        'Position',[350 40+(k-1)*390 850 350+(k-1)*390]);
    Simulink.SubSystem.deleteContents(sub);
    build_channel(sub,p);
    for j = 1:4
        labels = {'ambient','mode','manual','target'};
        v = sprintf('%s%d',labels{j},k);
        b = sprintf('%s/%s_%d',name,labels{j},k);
        add_block('simulink/Sources/From Workspace',b, ...
            'VariableName',v,'Position',[30+(j-1)*75 45+(k-1)*390 90+(j-1)*75 75+(k-1)*390]);
        add_line(name,sprintf('%s_%d/1',labels{j},k),sprintf('Channel_%d/%d',k,j),'autorouting','on');
    end
    outputs = {'command','angle','power','sensor','voltage'};
    for j = 1:5
        b = sprintf('%s/%s_%d',name,outputs{j},k);
        add_block('simulink/Sinks/To Workspace',b, ...
            'VariableName',sprintf('%s%d',outputs{j},k), ...
            'SaveFormat','Timeseries','Position',[930 40+(k-1)*390+j*55 1020 65+(k-1)*390+j*55]);
        add_line(name,sprintf('Channel_%d/%d',k,j),sprintf('%s_%d/1',outputs{j},k),'autorouting','on');
    end
end
save_system(name,file);
close_system(name);
fprintf('Model saved: %s\n',file);
end

function build_channel(s,p)
names = {'Ambient','Mode','Manual','Target'};
for i=1:4
    add_block('simulink/Sources/In1',[s '/' names{i}], ...
        'Port',num2str(i),'Position',[25 35+i*65 55 49+i*65]);
end
add('simulink/Math Operations/Sum','SensorSum',[130 85 160 120],{'Inputs','++'});
add('simulink/Math Operations/Gain','LampFeedback',[80 120 115 145],{'Gain',num2str(p.lampSensorGain)});
add('simulink/Discrete/Unit Delay','PowerDelay',[30 450 65 475],{'SampleTime',num2str(p.sampleTime),'InitialCondition','0'});
add('simulink/Discrete/Discrete Transfer Fcn','LdrFilter',[190 85 260 120], ...
    {'Numerator',mat2str(p.sampleTime/(p.filterTime+p.sampleTime)), ...
     'Denominator',mat2str([1 -(p.filterTime/(p.filterTime+p.sampleTime))]), ...
     'SampleTime',num2str(p.sampleTime)});
add('simulink/Math Operations/Sum','Error',[300 85 330 120],{'Inputs','+-'});
add('simulink/Discontinuities/Dead Zone','Deadband',[360 85 415 120], ...
    {'LowerValue',num2str(-p.deadband),'UpperValue',num2str(p.deadband)});
add('simulink/Math Operations/Gain','AutoGain',[445 85 480 120],{'Gain',num2str(p.autoGain)});
add('simulink/Discontinuities/Saturation','AutoLimit',[510 85 550 120],{'LowerLimit','0','UpperLimit','1'});
add('simulink/Discontinuities/Saturation','ManualLimit',[325 215 365 250],{'LowerLimit','0','UpperLimit','1'});
add('simulink/Sources/Constant','ManualMode',[325 265 355 285],{'Value','1'});
add('simulink/Logic and Bit Operations/Compare To Constant','IsManual',[385 265 440 290],{'relop','==','const','1'});
add('simulink/Signal Routing/Switch','AutoManual',[590 130 625 210],{'Threshold','0.5'});
add('simulink/Sources/Constant','Zero',[590 255 620 275],{'Value','0'});
add('simulink/Logic and Bit Operations/Compare To Constant','IsOff',[460 265 515 290],{'relop','==','const','0'});
add('simulink/Signal Routing/Switch','OffSwitch',[665 150 700 230],{'Threshold','0.5'});
add('simulink/Math Operations/Sum','DesiredDelta',[725 175 755 205],{'Inputs','+-'});
add('simulink/Discontinuities/Saturation','DeltaLimit',[785 175 830 205], ...
    {'UpperLimit',num2str(p.commandRate*p.sampleTime), ...
     'LowerLimit',num2str(-p.commandRate*p.sampleTime)});
add('simulink/Math Operations/Sum','SmoothCommand',[850 175 880 205],{'Inputs','++'});
add('simulink/Discrete/Unit Delay','CommandDelay',[850 225 890 250], ...
    {'SampleTime',num2str(p.sampleTime),'InitialCondition','0'});
add('simulink/Lookup Tables/1-D Lookup Table','PhaseAngle',[820 175 910 210], ...
    {'BreakpointsForDimension1',mat2str(p.commandGrid,12), ...
     'Table',mat2str(p.angleForCommand,12)});
add('simulink/Lookup Tables/1-D Lookup Table','PowerFraction',[945 175 1030 210], ...
    {'BreakpointsForDimension1',mat2str(p.angles),'Table',mat2str(p.powerFraction,12)});
add('simulink/Math Operations/Gain','Watts',[1060 175 1105 210], ...
    {'Gain',num2str(p.sourceRms^2/p.loadOhm)});
% Ideal instantaneous switch: conduction iff half-cycle phase >= angle.
add('simulink/Sources/Clock','Clock',[820 315 850 335],{});
add('simulink/Math Operations/Gain','Cycles',[880 315 930 340],{'Gain',num2str(2*p.frequency)});
add('simulink/Math Operations/Rounding Function','Floor',[960 315 1010 340],{'Operator','floor'});
add('simulink/Math Operations/Sum','Fraction',[1040 315 1070 345],{'Inputs','+-'});
add('simulink/Math Operations/Gain','AngleFraction',[945 240 990 265],{'Gain','1/180'});
add('simulink/Logic and Bit Operations/Relational Operator','Conduct',[1100 260 1150 295],{'Operator','>='});
add('simulink/Sources/Sine Wave','Source',[875 400 945 430], ...
    {'Amplitude',num2str(sqrt(2)*p.sourceRms),'Frequency',num2str(2*pi*p.frequency),'SampleTime',num2str(p.sampleTime)});
add('simulink/Math Operations/Product','LoadVoltage',[1200 330 1235 360],{});
outs={'Command','Angle','Power','Sensor','Voltage'};
for i=1:5
    add_block('simulink/Sinks/Out1',[s '/' outs{i}], ...
        'Port',num2str(i),'Position',[1290 70+i*75 1320 84+i*75]);
end
wire('Ambient/1','SensorSum/1'); wire('PowerDelay/1','LampFeedback/1'); wire('LampFeedback/1','SensorSum/2');
wire('SensorSum/1','LdrFilter/1'); wire('LdrFilter/1','Error/2'); wire('LdrFilter/1','Sensor/1');
wire('Target/1','Error/1'); wire('Error/1','Deadband/1'); wire('Deadband/1','AutoGain/1'); wire('AutoGain/1','AutoLimit/1');
wire('Manual/1','ManualLimit/1'); wire('Mode/1','IsManual/1'); wire('Mode/1','IsOff/1');
wire('ManualLimit/1','AutoManual/1'); wire('IsManual/1','AutoManual/2'); wire('AutoLimit/1','AutoManual/3');
wire('AutoManual/1','DesiredDelta/1'); wire('CommandDelay/1','DesiredDelta/2');
wire('DesiredDelta/1','DeltaLimit/1'); wire('DeltaLimit/1','SmoothCommand/1');
wire('CommandDelay/1','SmoothCommand/2'); wire('SmoothCommand/1','CommandDelay/1');
wire('Zero/1','OffSwitch/1'); wire('IsOff/1','OffSwitch/2');
wire('CommandDelay/1','OffSwitch/3');
wire('OffSwitch/1','Command/1'); wire('OffSwitch/1','PhaseAngle/1');
wire('PhaseAngle/1','Angle/1'); wire('PhaseAngle/1','PowerFraction/1');
wire('PowerFraction/1','Watts/1'); wire('PowerFraction/1','PowerDelay/1'); wire('Watts/1','Power/1');
wire('Clock/1','Cycles/1'); wire('Cycles/1','Floor/1'); wire('Cycles/1','Fraction/1'); wire('Floor/1','Fraction/2');
wire('PhaseAngle/1','AngleFraction/1'); wire('Fraction/1','Conduct/1'); wire('AngleFraction/1','Conduct/2');
wire('Conduct/1','LoadVoltage/1'); wire('Source/1','LoadVoltage/2'); wire('LoadVoltage/1','Voltage/1');
    function add(lib,n,pos,params)
        add_block(lib,[s '/' n],'Position',pos,params{:});
    end
    function wire(a,b)
        add_line(s,a,b,'autorouting','on');
    end
end
