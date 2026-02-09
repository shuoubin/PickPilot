"use client";
import React, { useState } from "react";
import { PlusOutlined } from "@ant-design/icons";
import {
  Alert,
  Button,
  Col,
  Drawer,
  Form,
  Input,
  InputNumber,
  Row,
  Select,
  Space,
  message,
} from "antd";
import { useMutation, useQueryClient } from "@tanstack/react-query";
import { createContainer } from "../api/MonitorAPI";
import type { WorkstationOption } from "../types/option";
import { NetworkMode } from "../types/container";

interface NewContainerComponentProps {
  workstationOptions: WorkstationOption[];
}
const NewContainerComponent: React.FC<NewContainerComponentProps> = ({
  workstationOptions,
}) => {
  const queryClient = useQueryClient();
  const [open, setOpen] = useState(false);
  const [form] = Form.useForm();
  const mutation = useMutation({
    mutationFn: createContainer,
    onSuccess: () => {
      message.success("创建容器成功");
    },
    onError: (error) => {
      console.error("创建容器失败:", error);
    },
    onSettled: () =>
      queryClient.invalidateQueries({ queryKey: ["containerData"] }),
  });

  const showDrawer = () => {
    setOpen(true);
  };

  const onClose = () => {
    setOpen(false);
  };

  const handleChange = (value: string) => {
    console.log(`selected ${value}`);
  };

  const handleSubmit = async () => {
    try {
      const values = await form.validateFields();

      const containerData = {
        name: values.name,
        image: values.image,
        cmd: values.cmd,
        env: values.env,
        volumes: values.mounts,
        cpus: values.cpus,
        memory: values.memory || 0,
        workstation_id: values.workstation_id,
        network: values.network,
        runtime: values.runtime,
        gpus: values.gpus,
      };
      mutation.mutate(containerData);
    } catch (error) {
      console.error("验证失败" + error);
    }
  };

  const options: {
    value: string;
    label: string;
  }[] = [];
  workstationOptions.forEach((value) => {
    options.push({ value: value.id, label: value.name });
  });

  return (
    <>
      <Button
        type="primary"
        onClick={showDrawer}
        icon={<PlusOutlined />}
        loading={mutation.isPending}
      >
        添加
      </Button>
      <Drawer
        title="添加一个容器"
        width={720}
        onClose={onClose}
        open={open}
        styles={{
          body: {
            paddingBottom: 80,
          },
        }}
        extra={
          <Space>
            <Button onClick={handleSubmit} type="primary">
              确定
            </Button>
          </Space>
        }
        footer={
          mutation.isError ? (
            <Space>
              <Alert
                message="Error"
                description={mutation.error.message}
                type="error"
                showIcon
              ></Alert>
            </Space>
          ) : (
            <></>
          )
        }
      >
        <Form
          form={form}
          layout="vertical"
          initialValues={{
            cmd: [],
            env: [],
            mounts: [],
            cpus: [],
            memory: 100,
            network: NetworkMode.NONE,
            runtime: "",
            gpus: "",
          }}
        >
          <Row gutter={16}>
            <Col span={12}>
              <Form.Item
                name="name"
                label="名称"
                rules={[{ required: true, message: "请输入容器名称" }]}
              >
                <Input placeholder="请输入容器名称" />
              </Form.Item>
            </Col>
            <Col span={12}>
              <Form.Item
                name="image"
                label="镜像地址"
                rules={[{ required: true, message: "请输入镜像地址" }]}
              >
                <Input
                  style={{ width: "100%" }}
                  addonBefore="https://"
                  placeholder="请输入镜像地址"
                />
              </Form.Item>
            </Col>
          </Row>
          <Row gutter={16}>
            <Col span={12}>
              <Form.Item
                name="cmd"
                label="启动命令"
                rules={[{ required: false, message: "请输入容器启动命令" }]}
              >
                <Select placeholder="请输入容器启动命令" mode="tags"></Select>
              </Form.Item>
            </Col>
            <Col span={12}>
              <Form.Item
                name="env"
                label="环境变量"
                rules={[{ required: false, message: "请输入容器环境变量" }]}
              >
                <Select placeholder="请输入容器环境变量" mode="tags"></Select>
              </Form.Item>
            </Col>
          </Row>
          <Row gutter={16}>
            <Col span={12}>
              <Form.Item
                name="mounts"
                label="挂载目录"
                rules={[{ required: false, message: "请输入挂载目录" }]}
              >
                <Select placeholder="请输入挂载目录" mode="tags"></Select>
              </Form.Item>
            </Col>
            <Col span={12}>
              <Form.Item
                name="cpus"
                label="CPU核心"
                rules={[{ required: false, message: "请输入容器CPU核心" }]}
              >
                <Select placeholder="请输入容器CPU核心" mode="tags"></Select>
              </Form.Item>
            </Col>
          </Row>
          <Row gutter={16}>
            <Col span={12}>
              <Form.Item
                name="memory"
                label="内存限制(MB)"
                rules={[{ required: false, message: "请输入内存限制" }]}
              >
                <InputNumber min={6} max={32768} placeholder="请输入内存限制" />
              </Form.Item>
            </Col>
            <Col span={12}>
              <Form.Item
                name="network"
                label="网络模式"
                rules={[{ required: false, message: "请选择网络模式" }]}
              >
                <Select placeholder="请选择网络模式">
                  <Select.Option value={NetworkMode.BRIDGE}>桥接</Select.Option>
                  <Select.Option value={NetworkMode.HOST}>主机</Select.Option>
                  <Select.Option value={NetworkMode.NONE}>无</Select.Option>
                </Select>
              </Form.Item>
            </Col>
          </Row>
          <Row gutter={16}>
            <Col span={12}>
              <Form.Item
                name="runtime"
                label="运行时"
                rules={[{ required: false, message: "请选择运行时" }]}
              >
                <Select placeholder="请选择运行时">
                  <Select.Option value="nvidia">NVIDIA</Select.Option>
                  <Select.Option value="">无</Select.Option>
                </Select>
              </Form.Item>
            </Col>
            <Col span={12}>
              <Form.Item
                name="gpus"
                label="GPU列表"
                rules={[{ required: false, message: "请选择GPU列表" }]}
              >
                <Select placeholder="请选择GPU列表">
                  <Select.Option value="all">所有</Select.Option>
                  <Select.Option value="">无</Select.Option>
                </Select>
              </Form.Item>
            </Col>
          </Row>
          <Row gutter={16}>
            <Col span={23}>
              <Form.Item
                name="workstation_id"
                label="工作站"
                rules={[{ required: true, message: "请选择工作站" }]}
              >
                <Select
                  style={{ width: 200 }}
                  onChange={handleChange}
                  options={options}
                />
              </Form.Item>
            </Col>
          </Row>
        </Form>
      </Drawer>
    </>
  );
};

export default NewContainerComponent;
