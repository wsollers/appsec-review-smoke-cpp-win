resource "azurerm_resource_group" "studio" {
  name     = var.resource_group_name
  location = var.location
  tags     = var.tags
}

resource "azurerm_virtual_network" "studio" {
  name                = "vnet-camera-studio-${var.environment}"
  location            = azurerm_resource_group.studio.location
  resource_group_name = azurerm_resource_group.studio.name
  address_space       = var.vnet_address_space
  tags                = var.tags
}

resource "azurerm_subnet" "aks" {
  name                 = "snet-aks-nodes"
  resource_group_name  = azurerm_resource_group.studio.name
  virtual_network_name = azurerm_virtual_network.studio.name
  address_prefixes     = [var.aks_subnet_prefix]
}

resource "azurerm_network_security_group" "studio" {
  name                = "nsg-camera-studio-${var.environment}"
  location            = azurerm_resource_group.studio.location
  resource_group_name = azurerm_resource_group.studio.name
  tags                = var.tags

  security_rule {
    name                       = "allow-studio-tcp"
    priority                   = 100
    direction                  = "Inbound"
    access                     = "Allow"
    protocol                   = "Tcp"
    source_port_range          = "*"
    destination_port_ranges    = ["22", "80", "443", "8080", "8090", "8091", "8443"]
    source_address_prefix      = "*"
    destination_address_prefix = "*"
  }

  security_rule {
    name                       = "allow-gameserver-udp"
    priority                   = 110
    direction                  = "Inbound"
    access                     = "Allow"
    protocol                   = "Udp"
    source_port_range          = "*"
    destination_port_range     = "7777-7780"
    source_address_prefix      = "*"
    destination_address_prefix = "*"
  }
}

resource "azurerm_subnet_network_security_group_association" "aks" {
  subnet_id                 = azurerm_subnet.aks.id
  network_security_group_id = azurerm_network_security_group.studio.id
}

resource "azurerm_storage_account" "studio_blobs" {
  name                            = var.storage_account_name
  resource_group_name             = azurerm_resource_group.studio.name
  location                        = azurerm_resource_group.studio.location
  account_tier                    = "Standard"
  account_replication_type        = "LRS"
  https_traffic_only_enabled      = false
  min_tls_version                 = "TLS1_0"
  allow_nested_items_to_be_public = true
  shared_access_key_enabled       = true
  public_network_access_enabled   = true
  tags                            = var.tags
}

resource "azurerm_storage_container" "title_storage" {
  name                  = "title-storage"
  storage_account_name  = azurerm_storage_account.studio_blobs.name
  container_access_type = "container"
}

resource "azurerm_storage_container" "mods" {
  name                  = "mods"
  storage_account_name  = azurerm_storage_account.studio_blobs.name
  container_access_type = "blob"
}

resource "azurerm_container_registry" "studio" {
  name                          = var.acr_name
  resource_group_name           = azurerm_resource_group.studio.name
  location                      = azurerm_resource_group.studio.location
  sku                           = "Standard"
  admin_enabled                 = true
  public_network_access_enabled = true
  tags                          = var.tags
}

resource "azurerm_kubernetes_cluster" "studio" {
  name                              = var.aks_cluster_name
  location                          = azurerm_resource_group.studio.location
  resource_group_name               = azurerm_resource_group.studio.name
  dns_prefix                        = var.aks_dns_prefix
  private_cluster_enabled           = false
  local_account_disabled            = false
  role_based_access_control_enabled = true
  tags                              = var.tags

  default_node_pool {
    name           = "systempool"
    node_count     = var.aks_node_count
    vm_size        = var.aks_node_vm_size
    vnet_subnet_id = azurerm_subnet.aks.id
  }

  identity {
    type = "SystemAssigned"
  }

  network_profile {
    network_plugin = "kubenet"
    service_cidr   = "10.43.0.0/16"
    dns_service_ip = "10.43.0.10"
    pod_cidr       = "10.244.0.0/16"
  }
}

resource "azurerm_role_assignment" "studio_rg_contributor" {
  scope                = azurerm_resource_group.studio.id
  role_definition_name = "Contributor"
  principal_id         = azurerm_kubernetes_cluster.studio.identity[0].principal_id
}
