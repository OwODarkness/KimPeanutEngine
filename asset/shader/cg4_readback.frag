#version 450
layout(location=0) out vec4 output_color;
layout(std430,binding=0) readonly buffer Draws {uvec4 records[];};
layout(std140,binding=1) uniform Dimensions {uvec4 extent;} c;
void main(){
    uint i=uint(gl_FragCoord.y)*c.extent.x+uint(gl_FragCoord.x),word=0u;
    if(i<c.extent.z){uvec4 r=records[i];word=r.w!=0u?0xffffffffu:r.y==0xffffffffu?0u:r.y+1u;}
    output_color=vec4(word&255u,(word>>8)&255u,(word>>16)&255u,(word>>24)&255u)/255.0;
}
